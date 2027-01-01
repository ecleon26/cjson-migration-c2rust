//! Public functions from `cJSON.h`, in header order.

use std::ptr;

use libc::{c_char, c_double, c_float, c_int, c_void, size_t};

use crate::internal::*;
use crate::parse::Parser;
use crate::print::print;
use crate::types::*;

/// The `(item->type & 0xFF) == type` check behind the cJSON_Is* functions. False for NULL.
///
/// # Safety
/// `item` must be NULL or valid.
unsafe fn has_type(item: *const cJSON, type_: c_int) -> bool {
    // SAFETY: guaranteed by the caller.
    let node = unsafe { item.as_ref() };

    node.is_some_and(|node| node.type_ & 0xFF == type_)
}

/// Creates an item holding a copy of `string`. NULL if `string` is NULL or an allocation fails.
///
/// # Safety
/// `string` must be NULL or NUL-terminated.
unsafe fn create_with_copy(type_: c_int, string: *const c_char) -> *mut cJSON {
    let item = create_item(type_);
    // SAFETY: NULL or a new item that nothing else points to.
    if let Some(node) = unsafe { item.as_mut() } {
        // SAFETY: the string is guaranteed by the caller, the hooks are valid.
        node.valuestring = unsafe { cJSON_strdup(string.cast(), &current_hooks()) }.cast();
        if node.valuestring.is_null() {
            // SAFETY: the item was created above and is not used after this.
            unsafe { cJSON_Delete(item) };
            return ptr::null_mut();
        }
    }

    item
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_Version() -> *const c_char {
    static mut VERSION: [c_char; 15] = [0; 15];
    let version = &raw mut VERSION as *mut c_char;

    // SAFETY: "1.7.19" fits in the buffer. As in C, the buffer is shared by all callers.
    unsafe {
        libc::sprintf(
            version,
            c"%i.%i.%i".as_ptr(),
            CJSON_VERSION_MAJOR,
            CJSON_VERSION_MINOR,
            CJSON_VERSION_PATCH,
        );
    }

    version
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_InitHooks(hooks: *mut cJSON_Hooks) {
    // SAFETY: the caller passes NULL or valid hooks.
    let hooks = unsafe { hooks.as_ref() };
    let malloc: unsafe extern "C" fn(size_t) -> *mut c_void = libc::malloc;
    let free: unsafe extern "C" fn(*mut c_void) = libc::free;

    // NULL hooks, or a NULL member, mean the libc default.
    let allocate = hooks.and_then(|hooks| hooks.malloc_fn).unwrap_or(malloc);
    let deallocate = hooks.and_then(|hooks| hooks.free_fn).unwrap_or(free);

    // use realloc only if both free and malloc are used
    let is_libc = ptr::fn_addr_eq(allocate, malloc) && ptr::fn_addr_eq(deallocate, free);
    let new_hooks = internal_hooks {
        allocate: Some(allocate),
        deallocate: Some(deallocate),
        reallocate: if is_libc { Some(libc::realloc) } else { None },
    };

    // SAFETY: as in C, the caller must not run this concurrently with other cJSON calls.
    unsafe { global_hooks = new_hooks };
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_Parse(value: *const c_char) -> *mut cJSON {
    // SAFETY: guaranteed by the caller.
    unsafe { cJSON_ParseWithOpts(value, ptr::null_mut(), 0) }
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_ParseWithLength(
    value: *const c_char,
    buffer_length: size_t,
) -> *mut cJSON {
    // SAFETY: guaranteed by the caller.
    unsafe { cJSON_ParseWithLengthOpts(value, buffer_length, ptr::null_mut(), 0) }
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_ParseWithOpts(
    value: *const c_char,
    return_parse_end: *mut *const c_char,
    require_null_terminated: cJSON_bool,
) -> *mut cJSON {
    // As in C, this leaves the error of the previous call in place.
    if value.is_null() {
        return ptr::null_mut();
    }

    // SAFETY: the caller passes a NUL-terminated string. The length includes the terminator
    // because of require_null_terminated.
    unsafe {
        let buffer_length = libc::strlen(value) + 1;
        cJSON_ParseWithLengthOpts(
            value,
            buffer_length,
            return_parse_end,
            require_null_terminated,
        )
    }
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_ParseWithLengthOpts(
    value: *const c_char,
    buffer_length: size_t,
    return_parse_end: *mut *const c_char,
    require_null_terminated: cJSON_bool,
) -> *mut cJSON {
    // SAFETY: plain write. As in C, parsing must not run concurrently.
    unsafe {
        global_error = error {
            json: ptr::null(),
            position: 0,
        }
    };
    if value.is_null() {
        return ptr::null_mut();
    }

    let mut buffer = parse_buffer {
        content: value.cast(),
        length: buffer_length,
        offset: 0,
        depth: 0,
        hooks: current_hooks(),
    };

    if buffer_length != 0 {
        // SAFETY: the hooks are valid.
        let item = unsafe { cJSON_New_Item(&current_hooks()) };
        // SAFETY: NULL or a new item that nothing else points to.
        if let Some(node) = unsafe { item.as_mut() } {
            // SAFETY: the caller passes a value that is readable for `buffer_length` bytes.
            let parser = unsafe { Parser::new(&mut buffer) };
            if parser.is_some_and(|mut parser| parser.document(node, require_null_terminated != 0))
            {
                if !return_parse_end.is_null() {
                    // SAFETY: the caller passes NULL or a valid pointer.
                    unsafe { *return_parse_end = value.wrapping_add(buffer.offset) };
                }
                return item;
            }
            // SAFETY: created above and not used after this.
            unsafe { cJSON_Delete(item) };
        }
    }

    // the error is at the offset, or at the last byte if that is past the end
    let position = buffer.offset.min(buffer_length.saturating_sub(1));
    if !return_parse_end.is_null() {
        // SAFETY: the caller passes NULL or a valid pointer.
        unsafe { *return_parse_end = value.wrapping_add(position) };
    }
    // SAFETY: plain write, see above.
    unsafe {
        global_error = error {
            json: value.cast(),
            position,
        }
    };

    ptr::null_mut()
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_Print(item: *const cJSON) -> *mut c_char {
    // SAFETY: the caller passes NULL or a valid item.
    print(unsafe { item.as_ref() }, 1, &current_hooks())
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_PrintUnformatted(item: *const cJSON) -> *mut c_char {
    // SAFETY: the caller passes NULL or a valid item.
    print(unsafe { item.as_ref() }, 0, &current_hooks())
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_PrintBuffered(
    item: *const cJSON,
    prebuffer: c_int,
    fmt: cJSON_bool,
) -> *mut c_char {
    let Ok(length) = size_t::try_from(prebuffer) else {
        return ptr::null_mut();
    };

    let hooks = current_hooks();
    let mut p = printbuffer {
        buffer: hooks.alloc(length).cast(),
        length,
        offset: 0,
        depth: 0,
        noalloc: 0,
        format: fmt,
        hooks,
    };
    if p.buffer.is_null() {
        return ptr::null_mut();
    }

    // SAFETY: the caller passes NULL or a valid item, and the buffer was set up above.
    if unsafe { print_value(item, &mut p) } == 0 {
        // As in C, this passes NULL to the hook if growing the buffer failed.
        // SAFETY: NULL or a block from the hooks that is not used after this.
        unsafe { hooks.dealloc(p.buffer.cast()) };
        return ptr::null_mut();
    }

    p.buffer.cast()
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_PrintPreallocated(
    item: *mut cJSON,
    buffer: *mut c_char,
    length: c_int,
    format: cJSON_bool,
) -> cJSON_bool {
    let Ok(length) = size_t::try_from(length) else {
        return 0;
    };
    if buffer.is_null() {
        return 0;
    }

    let mut p = printbuffer {
        buffer: buffer.cast(),
        length,
        offset: 0,
        depth: 0,
        noalloc: 1,
        format,
        hooks: current_hooks(),
    };

    // SAFETY: the caller passes NULL or a valid item, and a buffer of `length` bytes.
    unsafe { print_value(item, &mut p) }
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_Delete(item: *mut cJSON) {
    let mut item = item;
    while !item.is_null() {
        // SAFETY: the caller passes a valid item that it owns, so the whole chain is valid.
        let node = unsafe { &mut *item };
        let next = node.next;
        let is_reference = node.type_ & cJSON_IsReference != 0;

        if !is_reference && !node.child.is_null() {
            // SAFETY: an item that is not a reference owns its children.
            unsafe { cJSON_Delete(node.child) };
        }
        if !is_reference && !node.valuestring.is_null() {
            // SAFETY: an item that is not a reference owns its valuestring.
            unsafe { current_hooks().dealloc(node.valuestring.cast()) };
            node.valuestring = ptr::null_mut();
        }
        if node.type_ & cJSON_StringIsConst == 0 && !node.string.is_null() {
            // SAFETY: the item owns its name unless it is marked const.
            unsafe { current_hooks().dealloc(node.string.cast()) };
            node.string = ptr::null_mut();
        }
        // SAFETY: the item came from the hooks and is not used after this.
        unsafe { current_hooks().dealloc(item.cast()) };
        item = next;
    }
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_GetArraySize(array: *const cJSON) -> c_int {
    unimplemented!("cJSON_GetArraySize")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_GetArrayItem(array: *const cJSON, index: c_int) -> *mut cJSON {
    unimplemented!("cJSON_GetArrayItem")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_GetObjectItem(
    object: *const cJSON,
    string: *const c_char,
) -> *mut cJSON {
    unimplemented!("cJSON_GetObjectItem")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_GetObjectItemCaseSensitive(
    object: *const cJSON,
    string: *const c_char,
) -> *mut cJSON {
    unimplemented!("cJSON_GetObjectItemCaseSensitive")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_HasObjectItem(
    object: *const cJSON,
    string: *const c_char,
) -> cJSON_bool {
    unimplemented!("cJSON_HasObjectItem")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_GetErrorPtr() -> *const c_char {
    // SAFETY: plain reads. As in C, parsing must not run concurrently.
    let (json, position) = unsafe { (global_error.json, global_error.position) };

    json.wrapping_add(position).cast()
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_GetStringValue(item: *const cJSON) -> *mut c_char {
    // SAFETY: the caller passes NULL or a valid item.
    unsafe {
        if has_type(item, cJSON_String) {
            (*item).valuestring
        } else {
            ptr::null_mut()
        }
    }
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_GetNumberValue(item: *const cJSON) -> c_double {
    // SAFETY: the caller passes NULL or a valid item.
    unsafe {
        if has_type(item, cJSON_Number) {
            (*item).valuedouble
        } else {
            c_double::NAN
        }
    }
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_IsInvalid(item: *const cJSON) -> cJSON_bool {
    // SAFETY: the caller passes NULL or a valid item.
    unsafe { has_type(item, cJSON_Invalid) }.into()
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_IsFalse(item: *const cJSON) -> cJSON_bool {
    // SAFETY: the caller passes NULL or a valid item.
    unsafe { has_type(item, cJSON_False) }.into()
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_IsTrue(item: *const cJSON) -> cJSON_bool {
    // SAFETY: the caller passes NULL or a valid item.
    unsafe { has_type(item, cJSON_True) }.into()
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_IsBool(item: *const cJSON) -> cJSON_bool {
    // SAFETY: the caller passes NULL or a valid item.
    let node = unsafe { item.as_ref() };

    node.is_some_and(|node| node.type_ & (cJSON_True | cJSON_False) != 0)
        .into()
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_IsNull(item: *const cJSON) -> cJSON_bool {
    // SAFETY: the caller passes NULL or a valid item.
    unsafe { has_type(item, cJSON_NULL) }.into()
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_IsNumber(item: *const cJSON) -> cJSON_bool {
    // SAFETY: the caller passes NULL or a valid item.
    unsafe { has_type(item, cJSON_Number) }.into()
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_IsString(item: *const cJSON) -> cJSON_bool {
    // SAFETY: the caller passes NULL or a valid item.
    unsafe { has_type(item, cJSON_String) }.into()
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_IsArray(item: *const cJSON) -> cJSON_bool {
    // SAFETY: the caller passes NULL or a valid item.
    unsafe { has_type(item, cJSON_Array) }.into()
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_IsObject(item: *const cJSON) -> cJSON_bool {
    // SAFETY: the caller passes NULL or a valid item.
    unsafe { has_type(item, cJSON_Object) }.into()
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_IsRaw(item: *const cJSON) -> cJSON_bool {
    // SAFETY: the caller passes NULL or a valid item.
    unsafe { has_type(item, cJSON_Raw) }.into()
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_CreateNull() -> *mut cJSON {
    create_item(cJSON_NULL)
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_CreateTrue() -> *mut cJSON {
    create_item(cJSON_True)
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_CreateFalse() -> *mut cJSON {
    create_item(cJSON_False)
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_CreateBool(boolean: cJSON_bool) -> *mut cJSON {
    create_item(if boolean != 0 {
        cJSON_True
    } else {
        cJSON_False
    })
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_CreateNumber(num: c_double) -> *mut cJSON {
    let item = create_item(cJSON_Number);
    // SAFETY: NULL or a new item that nothing else points to.
    if let Some(node) = unsafe { item.as_mut() } {
        node.valuedouble = num;
        node.valueint = saturate_to_int(num);
    }

    item
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_CreateString(string: *const c_char) -> *mut cJSON {
    // SAFETY: the caller passes NULL or a NUL-terminated string.
    unsafe { create_with_copy(cJSON_String, string) }
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_CreateRaw(raw: *const c_char) -> *mut cJSON {
    // SAFETY: the caller passes NULL or a NUL-terminated string.
    unsafe { create_with_copy(cJSON_Raw, raw) }
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_CreateArray() -> *mut cJSON {
    create_item(cJSON_Array)
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_CreateObject() -> *mut cJSON {
    create_item(cJSON_Object)
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_CreateStringReference(string: *const c_char) -> *mut cJSON {
    let item = create_item(cJSON_String | cJSON_IsReference);
    // SAFETY: NULL or a new item that nothing else points to.
    if let Some(node) = unsafe { item.as_mut() } {
        node.valuestring = string.cast_mut();
    }

    item
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_CreateObjectReference(child: *const cJSON) -> *mut cJSON {
    let item = create_item(cJSON_Object | cJSON_IsReference);
    // SAFETY: NULL or a new item that nothing else points to.
    if let Some(node) = unsafe { item.as_mut() } {
        node.child = child.cast_mut();
    }

    item
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_CreateArrayReference(child: *const cJSON) -> *mut cJSON {
    let item = create_item(cJSON_Array | cJSON_IsReference);
    // SAFETY: NULL or a new item that nothing else points to.
    if let Some(node) = unsafe { item.as_mut() } {
        node.child = child.cast_mut();
    }

    item
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_CreateIntArray(numbers: *const c_int, count: c_int) -> *mut cJSON {
    unimplemented!("cJSON_CreateIntArray")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_CreateFloatArray(
    numbers: *const c_float,
    count: c_int,
) -> *mut cJSON {
    unimplemented!("cJSON_CreateFloatArray")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_CreateDoubleArray(
    numbers: *const c_double,
    count: c_int,
) -> *mut cJSON {
    unimplemented!("cJSON_CreateDoubleArray")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_CreateStringArray(
    strings: *const *const c_char,
    count: c_int,
) -> *mut cJSON {
    unimplemented!("cJSON_CreateStringArray")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_AddItemToArray(array: *mut cJSON, item: *mut cJSON) -> cJSON_bool {
    unimplemented!("cJSON_AddItemToArray")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_AddItemToObject(
    object: *mut cJSON,
    string: *const c_char,
    item: *mut cJSON,
) -> cJSON_bool {
    unimplemented!("cJSON_AddItemToObject")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_AddItemToObjectCS(
    object: *mut cJSON,
    string: *const c_char,
    item: *mut cJSON,
) -> cJSON_bool {
    unimplemented!("cJSON_AddItemToObjectCS")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_AddItemReferenceToArray(
    array: *mut cJSON,
    item: *mut cJSON,
) -> cJSON_bool {
    unimplemented!("cJSON_AddItemReferenceToArray")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_AddItemReferenceToObject(
    object: *mut cJSON,
    string: *const c_char,
    item: *mut cJSON,
) -> cJSON_bool {
    unimplemented!("cJSON_AddItemReferenceToObject")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_DetachItemViaPointer(
    parent: *mut cJSON,
    item: *mut cJSON,
) -> *mut cJSON {
    unimplemented!("cJSON_DetachItemViaPointer")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_DetachItemFromArray(array: *mut cJSON, which: c_int) -> *mut cJSON {
    unimplemented!("cJSON_DetachItemFromArray")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_DeleteItemFromArray(array: *mut cJSON, which: c_int) {
    unimplemented!("cJSON_DeleteItemFromArray")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_DetachItemFromObject(
    object: *mut cJSON,
    string: *const c_char,
) -> *mut cJSON {
    unimplemented!("cJSON_DetachItemFromObject")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_DetachItemFromObjectCaseSensitive(
    object: *mut cJSON,
    string: *const c_char,
) -> *mut cJSON {
    unimplemented!("cJSON_DetachItemFromObjectCaseSensitive")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_DeleteItemFromObject(object: *mut cJSON, string: *const c_char) {
    unimplemented!("cJSON_DeleteItemFromObject")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_DeleteItemFromObjectCaseSensitive(
    object: *mut cJSON,
    string: *const c_char,
) {
    unimplemented!("cJSON_DeleteItemFromObjectCaseSensitive")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_InsertItemInArray(
    array: *mut cJSON,
    which: c_int,
    newitem: *mut cJSON,
) -> cJSON_bool {
    unimplemented!("cJSON_InsertItemInArray")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_ReplaceItemViaPointer(
    parent: *mut cJSON,
    item: *mut cJSON,
    replacement: *mut cJSON,
) -> cJSON_bool {
    unimplemented!("cJSON_ReplaceItemViaPointer")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_ReplaceItemInArray(
    array: *mut cJSON,
    which: c_int,
    newitem: *mut cJSON,
) -> cJSON_bool {
    unimplemented!("cJSON_ReplaceItemInArray")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_ReplaceItemInObject(
    object: *mut cJSON,
    string: *const c_char,
    newitem: *mut cJSON,
) -> cJSON_bool {
    unimplemented!("cJSON_ReplaceItemInObject")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_ReplaceItemInObjectCaseSensitive(
    object: *mut cJSON,
    string: *const c_char,
    newitem: *mut cJSON,
) -> cJSON_bool {
    unimplemented!("cJSON_ReplaceItemInObjectCaseSensitive")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_Duplicate(item: *const cJSON, recurse: cJSON_bool) -> *mut cJSON {
    unimplemented!("cJSON_Duplicate")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_Compare(
    a: *const cJSON,
    b: *const cJSON,
    case_sensitive: cJSON_bool,
) -> cJSON_bool {
    unimplemented!("cJSON_Compare")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_Minify(json: *mut c_char) {
    unimplemented!("cJSON_Minify")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_AddNullToObject(
    object: *mut cJSON,
    name: *const c_char,
) -> *mut cJSON {
    unimplemented!("cJSON_AddNullToObject")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_AddTrueToObject(
    object: *mut cJSON,
    name: *const c_char,
) -> *mut cJSON {
    unimplemented!("cJSON_AddTrueToObject")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_AddFalseToObject(
    object: *mut cJSON,
    name: *const c_char,
) -> *mut cJSON {
    unimplemented!("cJSON_AddFalseToObject")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_AddBoolToObject(
    object: *mut cJSON,
    name: *const c_char,
    boolean: cJSON_bool,
) -> *mut cJSON {
    unimplemented!("cJSON_AddBoolToObject")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_AddNumberToObject(
    object: *mut cJSON,
    name: *const c_char,
    number: c_double,
) -> *mut cJSON {
    unimplemented!("cJSON_AddNumberToObject")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_AddStringToObject(
    object: *mut cJSON,
    name: *const c_char,
    string: *const c_char,
) -> *mut cJSON {
    unimplemented!("cJSON_AddStringToObject")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_AddRawToObject(
    object: *mut cJSON,
    name: *const c_char,
    raw: *const c_char,
) -> *mut cJSON {
    unimplemented!("cJSON_AddRawToObject")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_AddObjectToObject(
    object: *mut cJSON,
    name: *const c_char,
) -> *mut cJSON {
    unimplemented!("cJSON_AddObjectToObject")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_AddArrayToObject(
    object: *mut cJSON,
    name: *const c_char,
) -> *mut cJSON {
    unimplemented!("cJSON_AddArrayToObject")
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_SetNumberHelper(object: *mut cJSON, number: c_double) -> c_double {
    // SAFETY: the caller passes a valid item. C does not check for NULL here either.
    unsafe {
        (*object).valueint = saturate_to_int(number);
        (*object).valuedouble = number;
    }

    number
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_SetValuestring(
    object: *mut cJSON,
    valuestring: *const c_char,
) -> *mut c_char {
    // SAFETY: the caller passes NULL or a valid item.
    let Some(node) = (unsafe { object.as_mut() }) else {
        return ptr::null_mut();
    };
    // if object's type is not cJSON_String or is cJSON_IsReference, it should not set valuestring
    if node.type_ & cJSON_String == 0 || node.type_ & cJSON_IsReference != 0 {
        return ptr::null_mut();
    }
    // return NULL if the object is corrupted or valuestring is NULL
    if node.valuestring.is_null() || valuestring.is_null() {
        return ptr::null_mut();
    }

    // SAFETY: both are NUL-terminated strings.
    let (new_length, old_length) =
        unsafe { (libc::strlen(valuestring), libc::strlen(node.valuestring)) };

    if new_length <= old_length {
        // strcpy does not handle overlapping strings
        let new_start = valuestring as usize;
        let old_start = node.valuestring as usize;
        if !(new_start + new_length < old_start || old_start + old_length < new_start) {
            return ptr::null_mut();
        }
        // SAFETY: the strings do not overlap and the new one is no longer than the old one.
        unsafe { libc::strcpy(node.valuestring, valuestring) };
        return node.valuestring;
    }

    // SAFETY: a NUL-terminated string and valid hooks.
    let copy = unsafe { cJSON_strdup(valuestring.cast(), &current_hooks()) }.cast::<c_char>();
    if copy.is_null() {
        return ptr::null_mut();
    }
    // SAFETY: the item owns its old valuestring, which is replaced right after.
    unsafe { cJSON_free(node.valuestring.cast()) };
    node.valuestring = copy;

    copy
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_malloc(size: size_t) -> *mut c_void {
    current_hooks().alloc(size)
}

#[no_mangle]
pub unsafe extern "C" fn cJSON_free(object: *mut c_void) {
    // SAFETY: the caller passes NULL or a block from the same hooks.
    unsafe { current_hooks().dealloc(object) };
}
