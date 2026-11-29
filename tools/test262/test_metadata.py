import unittest

import metadata

SAMPLE = """// Copyright
/*---
esid: sec-let
description: >
  multi-line
  description: with colon
flags: [onlyStrict, async]
features: [let]
includes:
  - propertyHelper.js
  - compareArray.js
negative:
  phase: parse
  type: SyntaxError
---*/
$DONOTEVALUATE();
"""


class MetadataTest(unittest.TestCase):
    def test_parse(self):
        m = metadata.parse(SAMPLE)
        self.assertEqual(m.flags, {"onlyStrict", "async"})
        self.assertEqual(m.features, {"let"})
        self.assertEqual(m.includes, ["propertyHelper.js", "compareArray.js"])
        self.assertEqual(m.negative_phase, "parse")
        self.assertEqual(m.negative_type, "SyntaxError")

    def test_no_frontmatter(self):
        m = metadata.parse("var x;")
        self.assertEqual(m.flags, set())
        self.assertIsNone(m.negative_phase)

    def test_runtime_negative(self):
        m = metadata.parse("/*---\nnegative:\n  phase: runtime\n  type: Test262Error\n---*/")
        self.assertEqual(m.negative_phase, "runtime")


if __name__ == "__main__":
    unittest.main()
