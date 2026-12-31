//! Private types, state and functions from `cJSON.c` that the upstream tests use.
//! They get C symbols only with the `test-internals` feature.

use libc::{c_double, c_uchar, c_uint, c_void, size_t};

use crate::types::{cJSON, cJSON_bool};

#[repr(C)]
#[derive(Clone, Copy)]
pub struct internal_hooks {
    pub allocate: Option<unsafe extern "C" fn(size: size_t) -> *mut c_void>,
    pub deallocate: Option<unsafe extern "C" fn(pointer: *mut c_void)>,
    pub reallocate: Option<unsafe extern "C" fn(pointer: *mut c_void, size: size_t) -> *mut c_void>,
}

#[repr(C)]
pub struct parse_buffer {
    pub content: *const c_uchar,
    pub length: size_t,
    pub offset: size_t,
    /// How deeply nested (in arrays/objects) the input is at the current offset.
    pub depth: size_t,
    pub hooks: internal_hooks,
}

#[repr(C)]
pub struct printbuffer {
    pub buffer: *mut c_uchar,
    pub length: size_t,
    pub offset: size_t,
    /// Current nesting depth (for formatted printing).
    pub depth: size_t,
    pub noalloc: cJSON_bool,
    pub format: cJSON_bool,
    pub hooks: internal_hooks,
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub static mut global_hooks: internal_hooks = internal_hooks {
    allocate: Some(libc::malloc),
    deallocate: Some(libc::free),
    reallocate: Some(libc::realloc),
};

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn cJSON_strdup(
    string: *const c_uchar,
    hooks: *const internal_hooks,
) -> *mut c_uchar {
    unimplemented!("cJSON_strdup")
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn skip_utf8_bom(buffer: *mut parse_buffer) -> *mut parse_buffer {
    unimplemented!("skip_utf8_bom")
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn ensure(p: *mut printbuffer, needed: size_t) -> *mut c_uchar {
    unimplemented!("ensure")
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn compare_double(a: c_double, b: c_double) -> cJSON_bool {
    unimplemented!("compare_double")
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn add_item_to_array(array: *mut cJSON, item: *mut cJSON) -> cJSON_bool {
    unimplemented!("add_item_to_array")
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn parse_number(
    item: *mut cJSON,
    input_buffer: *mut parse_buffer,
) -> cJSON_bool {
    unimplemented!("parse_number")
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn parse_hex4(input: *const c_uchar) -> c_uint {
    unimplemented!("parse_hex4")
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn parse_string(
    item: *mut cJSON,
    input_buffer: *mut parse_buffer,
) -> cJSON_bool {
    unimplemented!("parse_string")
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn parse_value(
    item: *mut cJSON,
    input_buffer: *mut parse_buffer,
) -> cJSON_bool {
    unimplemented!("parse_value")
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn parse_array(
    item: *mut cJSON,
    input_buffer: *mut parse_buffer,
) -> cJSON_bool {
    unimplemented!("parse_array")
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn parse_object(
    item: *mut cJSON,
    input_buffer: *mut parse_buffer,
) -> cJSON_bool {
    unimplemented!("parse_object")
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn print_number(
    item: *const cJSON,
    output_buffer: *mut printbuffer,
) -> cJSON_bool {
    unimplemented!("print_number")
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn print_string_ptr(
    input: *const c_uchar,
    output_buffer: *mut printbuffer,
) -> cJSON_bool {
    unimplemented!("print_string_ptr")
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn print_value(
    item: *const cJSON,
    output_buffer: *mut printbuffer,
) -> cJSON_bool {
    unimplemented!("print_value")
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn print_array(
    item: *const cJSON,
    output_buffer: *mut printbuffer,
) -> cJSON_bool {
    unimplemented!("print_array")
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn print_object(
    item: *const cJSON,
    output_buffer: *mut printbuffer,
) -> cJSON_bool {
    unimplemented!("print_object")
}
