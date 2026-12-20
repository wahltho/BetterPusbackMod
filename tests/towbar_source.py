"""Project the towbar additions out of frozen legacy-controller fixtures.

The actual towbar branches are exercised separately, including the complete
brake and nosewheel publisher functions. Never update historical references
to the new implementation.
"""
import re


def without_towbar(source):
    begin = '/* BP_TOWBAR_BEGIN */'
    end = '/* BP_TOWBAR_END */'
    assert source.count(begin) == source.count(end)
    stripped = re.sub(r'(?ms)^/\* BP_TOWBAR_BEGIN \*/\n.*?'
                      r'^/\* BP_TOWBAR_END \*/\n', '', source)
    assert begin not in stripped and end not in stripped
    return stripped
