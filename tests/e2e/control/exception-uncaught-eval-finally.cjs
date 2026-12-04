// difftest: compare-stderr
eval("try {\n  throw new Error('eval');\n} finally {\n  0;\n}\n//# sourceURL=finally-source.js");
