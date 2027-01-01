//! Private types, state and functions from `cJSON.c`.
//! The ones the tests use get C symbols, only with the `test-internals` feature.

use std::ffi::CStr;
use std::ptr;

use libc::{c_double, c_int, c_uchar, c_uint, c_void, size_t};

use crate::parse::{hex4, Parser};
use crate::print::{nearly_equal, Printer};
use crate::types::{cJSON, cJSON_bool};

#[repr(C)]
#[derive(Clone, Copy)]
pub struct internal_hooks {
    pub allocate: Option<unsafe extern "C" fn(size: size_t) -> *mut c_void>,
    pub deallocate: Option<unsafe extern "C" fn(pointer: *mut c_void)>,
    pub reallocate: Option<unsafe extern "C" fn(pointer: *mut c_void, size: size_t) -> *mut c_void>,
}

impl internal_hooks {
    /// Calls the `allocate` hook.
    pub fn alloc(&self, size: size_t) -> *mut c_void {
        let allocate = self.allocate.expect("allocate hook is NULL");
        // SAFETY: the hook has malloc's contract, which accepts any size.
        unsafe { allocate(size) }
    }

    /// Calls the `deallocate` hook.
    ///
    /// # Safety
    /// `pointer` must be NULL or something the hook can free, and must not be used afterwards.
    pub unsafe fn dealloc(&self, pointer: *mut c_void) {
        let deallocate = self.deallocate.expect("deallocate hook is NULL");
        // SAFETY: guaranteed by the caller.
        unsafe { deallocate(pointer) }
    }

    /// Calls the `reallocate` hook. None if there is none.
    ///
    /// # Safety
    /// `pointer` must be NULL or a block from these hooks, and must not be used afterwards unless
    /// the result is NULL.
    pub unsafe fn realloc(&self, pointer: *mut c_void, size: size_t) -> Option<*mut c_void> {
        let reallocate = self.reallocate?;
        // SAFETY: guaranteed by the caller.
        Some(unsafe { reallocate(pointer, size) })
    }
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

/// The hooks in force right now. C reads `global_hooks` afresh for each call, so callers do too.
pub fn current_hooks() -> internal_hooks {
    // SAFETY: copies a plain value. As in C, cJSON_InitHooks must not run concurrently.
    unsafe { global_hooks }
}

pub struct error {
    pub json: *const c_uchar,
    pub position: size_t,
}

pub static mut global_error: error = error {
    json: ptr::null(),
    position: 0,
};

/// The `double` to `valueint` conversion used wherever C sets a number: saturating, then a cast.
pub fn saturate_to_int(number: c_double) -> c_int {
    if number >= c_int::MAX as c_double {
        c_int::MAX
    } else if number <= c_int::MIN as c_double {
        c_int::MIN
    } else if number.is_nan() && cfg!(any(target_arch = "x86", target_arch = "x86_64")) {
        // `(int)NaN` is undefined in C; the x86 conversion instruction yields INT_MIN.
        c_int::MIN
    } else {
        number as c_int
    }
}

/// The decimal point of the current locale. Only its first byte, as in C.
pub fn get_decimal_point() -> c_uchar {
    // SAFETY: localeconv always returns a valid struct with a terminated decimal_point.
    unsafe { *(*libc::localeconv()).decimal_point as c_uchar }
}

/// Allocates a zeroed item with the global hooks and sets its type. NULL if allocation fails.
pub fn create_item(type_: c_int) -> *mut cJSON {
    // SAFETY: the pointer to the hooks is valid for the call.
    let item = unsafe { cJSON_New_Item(&current_hooks()) };
    // SAFETY: NULL or a freshly allocated, zeroed item that nothing else points to.
    if let Some(node) = unsafe { item.as_mut() } {
        node.type_ = type_;
    }
    item
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn cJSON_strdup(
    string: *const c_uchar,
    hooks: *const internal_hooks,
) -> *mut c_uchar {
    if string.is_null() {
        return ptr::null_mut();
    }

    // SAFETY: the caller passes a NUL-terminated string.
    let length = unsafe { libc::strlen(string.cast()) } + 1;
    // SAFETY: the caller passes valid hooks.
    let copy: *mut c_uchar = unsafe { &*hooks }.alloc(length).cast();
    if copy.is_null() {
        return ptr::null_mut();
    }
    // SAFETY: both sides hold `length` bytes and the new block cannot overlap the string.
    unsafe { ptr::copy_nonoverlapping(string, copy, length) };

    copy
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn cJSON_New_Item(hooks: *const internal_hooks) -> *mut cJSON {
    // SAFETY: the caller passes valid hooks.
    let node: *mut cJSON = unsafe { &*hooks }.alloc(size_of::<cJSON>()).cast();
    if !node.is_null() {
        // SAFETY: the block is large enough for one cJSON, and all-zero is a valid cJSON.
        unsafe { ptr::write_bytes(node, 0, 1) };
    }

    node
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn skip_utf8_bom(buffer: *mut parse_buffer) -> *mut parse_buffer {
    // SAFETY: the caller passes NULL or a valid buffer.
    let parser = unsafe { Parser::new(buffer) };
    if parser.is_some_and(|mut parser| parser.skip_utf8_bom()) {
        buffer
    } else {
        ptr::null_mut()
    }
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn ensure(p: *mut printbuffer, needed: size_t) -> *mut c_uchar {
    // SAFETY: the caller passes NULL or a valid buffer.
    unsafe { Printer::new(p) }.map_or(ptr::null_mut(), |mut printer| printer.reserve(needed))
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn compare_double(a: c_double, b: c_double) -> cJSON_bool {
    nearly_equal(a, b).into()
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
    // SAFETY: the caller passes NULL or a valid buffer.
    let parser = unsafe { Parser::new(input_buffer) };
    // SAFETY: the caller passes a valid item.
    parser
        .is_some_and(|mut parser| parser.number(unsafe { &mut *item }))
        .into()
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn parse_hex4(input: *const c_uchar) -> c_uint {
    // SAFETY: the caller passes 4 digits. As in C, nothing is read after an invalid one.
    hex4((0..4).map(|index| unsafe { *input.add(index) }))
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn parse_string(
    item: *mut cJSON,
    input_buffer: *mut parse_buffer,
) -> cJSON_bool {
    // SAFETY: the caller passes NULL or a valid buffer.
    let parser = unsafe { Parser::new(input_buffer) };
    // SAFETY: the caller passes a valid item.
    parser
        .is_some_and(|mut parser| parser.string(unsafe { &mut *item }))
        .into()
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn parse_value(
    item: *mut cJSON,
    input_buffer: *mut parse_buffer,
) -> cJSON_bool {
    // SAFETY: the caller passes NULL or a valid buffer.
    let parser = unsafe { Parser::new(input_buffer) };
    // SAFETY: the caller passes a valid item.
    parser
        .is_some_and(|mut parser| parser.value(unsafe { &mut *item }))
        .into()
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn parse_array(
    item: *mut cJSON,
    input_buffer: *mut parse_buffer,
) -> cJSON_bool {
    // SAFETY: the caller passes NULL or a valid buffer.
    let parser = unsafe { Parser::new(input_buffer) };
    // SAFETY: the caller passes a valid item.
    parser
        .is_some_and(|mut parser| parser.array(unsafe { &mut *item }))
        .into()
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn parse_object(
    item: *mut cJSON,
    input_buffer: *mut parse_buffer,
) -> cJSON_bool {
    // SAFETY: the caller passes NULL or a valid buffer.
    let parser = unsafe { Parser::new(input_buffer) };
    // SAFETY: the caller passes a valid item.
    parser
        .is_some_and(|mut parser| parser.object(unsafe { &mut *item }))
        .into()
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn print_number(
    item: *const cJSON,
    output_buffer: *mut printbuffer,
) -> cJSON_bool {
    // SAFETY: the caller passes NULL or a valid buffer.
    let printer = unsafe { Printer::new(output_buffer) };
    // SAFETY: the caller passes a valid item.
    printer
        .and_then(|mut printer| printer.number(unsafe { &*item }))
        .is_some()
        .into()
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn print_string_ptr(
    input: *const c_uchar,
    output_buffer: *mut printbuffer,
) -> cJSON_bool {
    // SAFETY: the caller passes NULL or a valid buffer.
    let printer = unsafe { Printer::new(output_buffer) };
    let input = (!input.is_null())
        // SAFETY: the caller passes NULL or a terminated string.
        .then(|| unsafe { CStr::from_ptr(input.cast()) }.to_bytes_with_nul());
    printer
        .and_then(|mut printer| printer.string_ptr(input))
        .is_some()
        .into()
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn print_value(
    item: *const cJSON,
    output_buffer: *mut printbuffer,
) -> cJSON_bool {
    // SAFETY: the caller passes NULL or a valid buffer.
    let printer = unsafe { Printer::new(output_buffer) };
    // SAFETY: the caller passes NULL or a valid item.
    let item = unsafe { item.as_ref() };
    printer
        .zip(item)
        .and_then(|(mut printer, item)| printer.value(item))
        .is_some()
        .into()
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn print_array(
    item: *const cJSON,
    output_buffer: *mut printbuffer,
) -> cJSON_bool {
    // SAFETY: the caller passes NULL or a valid buffer.
    let printer = unsafe { Printer::new(output_buffer) };
    // SAFETY: the caller passes a valid item.
    printer
        .and_then(|mut printer| printer.array(unsafe { &*item }))
        .is_some()
        .into()
}

#[cfg_attr(feature = "test-internals", no_mangle)]
pub unsafe extern "C" fn print_object(
    item: *const cJSON,
    output_buffer: *mut printbuffer,
) -> cJSON_bool {
    // SAFETY: the caller passes NULL or a valid buffer.
    let printer = unsafe { Printer::new(output_buffer) };
    // SAFETY: the caller passes a valid item.
    printer
        .and_then(|mut printer| printer.object(unsafe { &*item }))
        .is_some()
        .into()
}
