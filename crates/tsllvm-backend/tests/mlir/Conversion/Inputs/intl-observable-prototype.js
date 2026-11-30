const { constructor: { prototype: p } } = "";
p["localeCompare"] = () => 24;
"a".localeCompare("b", "en-US");
