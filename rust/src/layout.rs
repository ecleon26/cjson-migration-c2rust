//! Compares the Rust types and constants with what the C compiler sees in the C header.

use std::fmt::Write;
use std::mem::{align_of, offset_of, size_of};
use std::path::Path;
use std::process::Command;

use crate::types::*;

/// Compiles and runs a probe from `rust/layout/` and returns what it prints.
fn c_layout(probe: &str) -> String {
    let source = Path::new(env!("CARGO_MANIFEST_DIR"))
        .join("layout")
        .join(probe);
    let binary = std::env::temp_dir().join(format!("cjson-{probe}-{}", std::process::id()));
    let status = Command::new("cc")
        .arg("-std=c11")
        .arg(&source)
        .arg("-o")
        .arg(&binary)
        .status()
        .expect("cannot run cc");
    assert!(status.success(), "cannot compile {}", source.display());
    let output = Command::new(&binary).output().expect("cannot run probe");
    std::fs::remove_file(&binary).unwrap();
    assert!(output.status.success());
    String::from_utf8(output.stdout).unwrap()
}

fn size_of_field<T, F>(_: fn(&T) -> &F) -> usize {
    size_of::<F>()
}

macro_rules! layout_of {
    ($out:ident, $type:ident $(, $field:ident as $c_name:literal)*) => {
        writeln!($out, "{} size={} align={}", stringify!($type), size_of::<$type>(), align_of::<$type>()).unwrap();
        $(writeln!(
            $out,
            "{}.{} offset={} size={}",
            stringify!($type),
            $c_name,
            offset_of!($type, $field),
            size_of_field(|value: &$type| &value.$field)
        ).unwrap();)*
    };
}

macro_rules! constants {
    ($out:ident $(, $name:ident)*) => {
        $(writeln!($out, "{} = {}", stringify!($name), $name).unwrap();)*
    };
}

#[test]
fn public_types_and_constants_match_header() {
    let mut rust = String::new();
    layout_of!(rust, cJSON, next as "next", prev as "prev", child as "child", type_ as "type",
        valuestring as "valuestring", valueint as "valueint", valuedouble as "valuedouble", string as "string");
    layout_of!(rust, cJSON_Hooks, malloc_fn as "malloc_fn", free_fn as "free_fn");
    layout_of!(rust, cJSON_bool);
    constants!(
        rust,
        CJSON_VERSION_MAJOR,
        CJSON_VERSION_MINOR,
        CJSON_VERSION_PATCH,
        cJSON_Invalid,
        cJSON_False,
        cJSON_True,
        cJSON_NULL,
        cJSON_Number,
        cJSON_String,
        cJSON_Array,
        cJSON_Object,
        cJSON_Raw,
        cJSON_IsReference,
        cJSON_StringIsConst,
        CJSON_NESTING_LIMIT,
        CJSON_CIRCULAR_LIMIT
    );
    assert_eq!(rust, c_layout("public.c"));
}
