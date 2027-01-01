//! Drop-in port of cJSON 1.7.19. See `docs/RULES.md` for the porting rules.

// Names follow the C headers.
#![allow(non_camel_case_types, non_snake_case, non_upper_case_globals)]
// RULES.md 6: explicit unsafe blocks, each with a SAFETY comment.
#![deny(unsafe_op_in_unsafe_fn, clippy::undocumented_unsafe_blocks)]
// Callers follow the C contract documented in the headers.
#![allow(clippy::missing_safety_doc)]
// Remove once the stubs are ported.
#![allow(dead_code, unused_variables)]

mod cjson;
mod cjson_utils;
mod internal;
mod parse;
mod print;
mod types;

#[cfg(test)]
mod layout;
