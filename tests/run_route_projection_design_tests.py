#!/usr/bin/env python3
"""Host-test the actual projection owners; never builds an X-Plane plugin."""
import argparse
import csv
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys

sys.dont_write_bytecode = True
import run_pushback_speed_tests as fixture
from route_projection_source import (BASELINE, without_route_projection,
                                     without_route_projection_header)
from route_feasibility_source import without_route_feasibility

REPO = Path(__file__).resolve().parents[1]
LIB = REPO.parent / 'libacfutils'


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def product_hashes():
    return {str(p): sha(p) for p in (REPO / 'src').rglob('*') if p.is_file()}


def function(source, name):
    match=re.search(r'^(?:static\s+)?\w+\s*\*?\s+'+re.escape(name)+
        r'\([^;{}]*\)\s*\{',source,re.M)
    assert match, name
    depth=1
    for token in re.finditer(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"|[{}]',
                            source[match.end():],re.S):
        depth+=(token.group()=='{')-(token.group()=='}')
        if not depth:
            return source[match.start():match.end()+token.end()]
    raise AssertionError(name)


def trace_cases(path):
    with path.open() as stream:
        rows = list(csv.DictReader(line for line in stream if not line.startswith('#')))
    rows = [r for r in rows if r['step_name'] == 'pushing']
    anchor = [float(rows[0][key]) for key in ('segment_start_x', 'segment_start_z')]
    segments, seen = [], set()
    for r in rows:
        key = tuple(r[k] for k in ('segment_start_x', 'segment_start_z',
                                   'segment_end_x', 'segment_end_z'))
        if key in seen:
            continue
        seen.add(key)
        start = [float(r[k])-anchor[i] for i,k in enumerate(('segment_start_x','segment_start_z'))]
        end = [float(r[k])-anchor[i] for i,k in enumerate(('segment_end_x','segment_end_z'))]
        turn = r['segment_type'] == 'turn'
        # Reverse turn: decreasing heading has center on the aircraft's right.
        delta = (float(r['segment_end_heading_deg'])-float(r['segment_start_hdg'])+180)%360-180
        geometry = ('.turn={.r='+r['segment_radius_m']+',.right='+str(int(delta < 0))+'}'
                    if turn else '.len='+str(sum((a-b)**2 for a,b in zip(start,end))**.5))
        segments.append('{.type='+('SEG_TYPE_TURN' if turn else 'SEG_TYPE_STRAIGHT')+
            ',.start_pos={'+','.join(map(repr,start))+'},.end_pos={'+','.join(map(repr,end))+
            '},.start_hdg='+r['segment_start_hdg']+',.end_hdg='+r['segment_end_heading_deg']+
            ',.backward=B_TRUE,.have_local_coords=B_TRUE,.user_placed=B_TRUE,'+geometry+'}')
    assert len(segments) == 4, 'Expected the reviewed CYLW four-segment route'
    samples=[]
    for r in rows:
        if float(r['sim_time_s']) > float(rows[0]['sim_time_s'])+3:
            break
        if not r['route_rhdg']:
            continue
        x=float(r['route_fixed_x'])-anchor[0]
        z=float(r['route_fixed_z'])-anchor[1]
        # Trace rhdg uses travel heading; reverse vehicle heading differs by 180.
        heading=(float(r['route_line_hdg'])-float(r['route_rhdg'])-180)%360
        samples.append('{.position={.pos={'+repr(x)+','+repr(z)+'},.hdg='+repr(heading)+
            ',.spd=-.2},.dt='+r['frame_dt_s']+',.recorded='+r['route_steer_cmd_deg']+'}')
    return ('static const seg_t trace_segments[]={\n'+',\n'.join(segments)+'\n};\n'+
        'typedef struct {vehicle_pos_t position; double dt,recorded;} frozen_sample_t;\n'+
        'static const frozen_sample_t frozen_samples[]={\n'+',\n'.join(samples)+'\n};\n')


def prepare(out, trace):
    fixture.protection()
    driving=without_route_feasibility('driving.c', (REPO/'src/driving.c').read_text())
    frozen=subprocess.check_output(['git','show',BASELINE+':src/driving.c'],
                                   cwd=REPO,text=True)
    assert without_route_projection(driving)==frozen
    header=without_route_feasibility('driving.h', (REPO/'src/driving.h').read_text())
    assert without_route_projection_header(header)==subprocess.check_output(
        ['git','show',BASELINE+':src/driving.h'],cwd=REPO,text=True)
    # Mutations of conversion, constants, transaction and matching must fail.
    mutations=(('ROUTE_PROJECTION_MAX_PASSES 4','ROUTE_PROJECTION_MAX_PASSES 5'),
        ('ROUTE_PROJECTION_EPSILON_M 0.01','ROUTE_PROJECTION_EPSILON_M 0.1'),
        ('seg->len = length;','seg->len = length + 1;'),
        ('list_move_tail(destination, &staged);','list_move_tail(&staged, destination);'),
        ('rel_hdg(route->hdg, anchor->hdg)','rel_hdg(route->hdg, anchor->hdg) + 1'))
    for before,after in mutations:
        assert driving.count(before)==1, before
        try:
            normalized=without_route_projection(driving.replace(before,after))
            assert normalized==frozen
        except AssertionError:
            continue
        raise AssertionError('Source guard accepted '+after)
    # Reuse exact geometry/route extraction, without compiling operation owners.
    full=out/'owners';full.mkdir()
    fixture.prepare(full, None, False, True, False)
    (out/'projection_driving.inc').write_text((full/'speed_driving.inc').read_text())
    geom=(LIB/'src/geom.c').read_text()
    base=(full/'speed_geometry.inc').read_text()
    datum=re.search(r'const ellip_t wgs84 = \{.*?\};',geom,re.S).group()
    extra=fixture.definitions(geom,['geo2ecef_mtr','vect3_dist','vect3_abs','vect3_sub'])
    (out/'projection_geometry.inc').write_text(base+'\n'+datum+'\n'+extra)
    original='\n'.join(function(frozen,n) for n in ('seg_world2local','seg_local2world'))
    original=re.sub(r'\b(seg_world2local|seg_local2world)\b',r'original_\1',original)
    (out/'projection_original.inc').write_text(original)
    constants=fixture.constants(driving,
        'ROUTE_PROJECTION_MAX_PASSES ROUTE_PROJECTION_EPSILON_M')
    conversion='\n'.join(function(driving,n) for n in (
        'route_projection_geo_valid','route_projection_local_valid',
        'geo_to_terrain_local','seg_world2local','route_copy_local'))
    (out/'projection_conversion.inc').write_text(constants+'\n'+conversion)
    owners=['route_free','route_table_compar','route_table_create','route_table_destroy',
            'routes_free','legacy_route_matches','legacy_route_find']
    extracted='\n'.join(function(driving,n) for n in owners)
    for name in ('route_load','route_load_legacy'):
        extracted+='\n'+function(driving,name)
    (out/'projection_loaders.inc').write_text(extracted)
    (out/'projection_trace_cases.inc').write_text(trace_cases(trace))
    (out/'host_string_compat.h').write_text('#include <string.h>\n#undef strlcpy\n')


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--affected',type=Path,required=True)
    parser.add_argument('--output',type=Path,required=True)
    args=parser.parse_args()
    out=args.output.resolve()
    assert not out.is_relative_to(REPO.parent), 'Generated host outputs must be outside source tree'
    out.mkdir(parents=True,exist_ok=True)
    assert not any(out.iterdir()), 'Use a new empty evidence directory'
    before=product_hashes()
    prepare(out,args.affected)
    commands=[];results={}
    for label,flags in [('normal',[]),('sanitized',['-fsanitize=address,undefined',
                                                  '-fno-omit-frame-pointer'])]:
        binary=out/('projection-'+label)
        command=[os.environ.get('CC','cc'),'-std=c99','-Wall','-Wextra','-Werror',
            '-Wno-unused-function','-DDEBUG','-D_GNU_SOURCE','-DAPL=0','-DIBM=0',
            '-DLIN=1','-DXPLM200=1','-DXPLM300=1','-DXPLM400=1',*flags,
            '-include',str(out/'host_string_compat.h'),
            '-I'+str(out),'-I'+str(REPO/'tests'),'-I'+str(REPO/'src'),
            '-I'+str(LIB/'src'),'-I'+str(LIB/'SDK/CHeaders/XPLM'),
            str(REPO/'tests/route_projection_design_test.c'),str(LIB/'src/list.c'),
            str(LIB/'src/avl.c'),'-lm','-o',str(binary)]
        subprocess.run(command,check=True);commands.append(command)
        run=subprocess.run([str(binary)],text=True,capture_output=True,
            env=dict(os.environ,UBSAN_OPTIONS='halt_on_error=1',
                     ASAN_OPTIONS='halt_on_error=1:detect_leaks=0'))
        (out/(label+'.log')).write_text(run.stdout+run.stderr)
        if run.returncode:
            print(run.stdout+run.stderr,file=sys.stderr)
            run.check_returncode()
        results[label]=json.loads(run.stdout)
    assert results['normal']==results['sanitized']
    assert before==product_hashes(), 'Product source changed during host tests'
    manifest=dict(product_sources=before,trace={str(args.affected):sha(args.affected)},
        test_sources={str(p):sha(p) for p in (Path(__file__),
            REPO/'tests/route_projection_design_test.c',REPO/'tests/route_projection_source.py')},
        generated_sources={str(p):sha(p) for p in out.rglob('*')
                           if p.suffix in ('.inc','.h','.c')},commands=commands)
    (out/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
    (out/'results.json').write_text(json.dumps(results,indent=2)+'\n')
    print(json.dumps(results,indent=2))


if __name__=='__main__':
    main()
