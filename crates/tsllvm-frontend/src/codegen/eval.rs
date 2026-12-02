//! Ahead-of-time `eval`: direct eval caller environments, Script
//! evaluation and the bindings a sloppy direct eval introduces.

use super::*;

pub(super) mod direct;
pub(super) mod script;
pub(super) mod variables;
