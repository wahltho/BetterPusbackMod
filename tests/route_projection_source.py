"""Allow only the reviewed projection delta in existing frozen-source guards."""
import hashlib
from pathlib import Path
import re
import subprocess

BASELINE = "c039c03b5114d7ae487bb676846284514c913f66"
REPO = Path(__file__).resolve().parents[1]
HASHES = {
    "helpers": "e76518cd0dc67de83d1b22b42d145e2b14370fc8464a68d0e3950a6da7b46ed6",
    "seg_world2local": "fdfdeb3d31e5849302b413d582168efe5f325dd0c20472a7b7d14e5a37ea19b5",
    "route_copy_local": "5f993776fcf4a08f4d21aac081271aae7021b5d5b788ef5dd23a7b9967c8b4e3",
    "route_load": "481106d0abaa78f2ee46a856247ea385f62442af2056b6dad7bff243ae7bf5db",
    "route_load_legacy": "104b3a5f19a1764450d1a391d45bc26419d705358cec8094e141352105b8d378",
}


def function(source, name):
    match = re.search(r'^(?:static\s+)?\w+\s*\*?\s+' + re.escape(name) +
                      r'\([^;{}]*\)\s*\{', source, re.M)
    assert match, name
    depth = 1
    for token in re.finditer(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"|[{}]',
                            source[match.end():], re.S):
        depth += (token.group() == '{') - (token.group() == '}')
        if not depth:
            return source[match.start():match.end() + token.end()]
    raise AssertionError(name)


def checked(source, name):
    assert hashlib.sha256(source.encode()).hexdigest() == HASHES[name], name
    return source


def without_route_projection(source):
    """Reverse exact approved owners; all surrounding source stays protected."""
    baseline = subprocess.check_output(
        ['git', 'show', BASELINE + ':src/driving.c'], cwd=REPO, text=True)
    start = source.index('#define ROUTE_PROJECTION_MAX_PASSES ')
    end = source.index('/* Converts a seg_t', start)
    helpers = checked(source[start:end], 'helpers')
    source = source.replace(helpers, '', 1)
    for name in ('seg_world2local', 'route_load', 'route_load_legacy'):
        body = checked(function(source, name), name)
        source = source.replace(body, function(baseline, name), 1)
    copy = checked(function(source, 'route_copy_local'), 'route_copy_local')
    source = source.replace(copy + '\n\n', '', 1)
    assert source.count('#include <float.h>\n') == 1
    return source.replace('#include <float.h>\n', '', 1)


def without_route_projection_header(source):
    new = ('/* Failure leaves all fields unchanged; already-local segments are untouched. */\n'
           'bool_t seg_world2local(seg_t *seg);')
    assert source.count(new) == 1
    return source.replace(new, 'void seg_world2local(seg_t *seg);', 1)
