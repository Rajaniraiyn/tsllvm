//! A predicate selects one compiled path. Both paths return a boxed value.

use super::*;

impl FnGen<'_, '_, '_> {
    pub(super) fn guarded_value(
        &mut self,
        predicate: &str,
        fast: impl FnOnce(&mut Self) -> Result<String>,
        generic: impl FnOnce(&mut Self) -> Result<String>,
    ) -> Result<String> {
        let pass = self.block();
        let fail = self.block();
        let join = self.block();
        self.term(format!("cf.cond_br {predicate}, {pass}, {fail}"));

        self.start(&pass);
        let fast = fast(self)?;
        self.term(format!("cf.br {join}({fast} : !dyn.value)"));

        self.start(&fail);
        let generic = generic(self)?;
        self.term(format!("cf.br {join}({generic} : !dyn.value)"));

        let result = self.start_with_arg(&join);
        for source in [&fast, &generic] {
            self.flow
                .connect(self.value_flow(source), self.value_flow(&result));
        }
        if let Some((&fast, &generic)) = self
            .string_bounds
            .get(&fast)
            .zip(self.string_bounds.get(&generic))
        {
            self.string_bounds.insert(result.clone(), fast.max(generic));
        }
        Ok(result)
    }
}
