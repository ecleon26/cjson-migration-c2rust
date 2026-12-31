//! Public functions from `cJSON_Utils.h`, in header order. All stubs for now.

use libc::{c_char, c_int};

use crate::types::cJSON;

#[no_mangle]
pub unsafe extern "C" fn cJSONUtils_GetPointer(
    object: *mut cJSON,
    pointer: *const c_char,
) -> *mut cJSON {
    unimplemented!("cJSONUtils_GetPointer")
}

#[no_mangle]
pub unsafe extern "C" fn cJSONUtils_GetPointerCaseSensitive(
    object: *mut cJSON,
    pointer: *const c_char,
) -> *mut cJSON {
    unimplemented!("cJSONUtils_GetPointerCaseSensitive")
}

#[no_mangle]
pub unsafe extern "C" fn cJSONUtils_GeneratePatches(
    from: *mut cJSON,
    to: *mut cJSON,
) -> *mut cJSON {
    unimplemented!("cJSONUtils_GeneratePatches")
}

#[no_mangle]
pub unsafe extern "C" fn cJSONUtils_GeneratePatchesCaseSensitive(
    from: *mut cJSON,
    to: *mut cJSON,
) -> *mut cJSON {
    unimplemented!("cJSONUtils_GeneratePatchesCaseSensitive")
}

#[no_mangle]
pub unsafe extern "C" fn cJSONUtils_AddPatchToArray(
    array: *mut cJSON,
    operation: *const c_char,
    path: *const c_char,
    value: *const cJSON,
) {
    unimplemented!("cJSONUtils_AddPatchToArray")
}

#[no_mangle]
pub unsafe extern "C" fn cJSONUtils_ApplyPatches(
    object: *mut cJSON,
    patches: *const cJSON,
) -> c_int {
    unimplemented!("cJSONUtils_ApplyPatches")
}

#[no_mangle]
pub unsafe extern "C" fn cJSONUtils_ApplyPatchesCaseSensitive(
    object: *mut cJSON,
    patches: *const cJSON,
) -> c_int {
    unimplemented!("cJSONUtils_ApplyPatchesCaseSensitive")
}

#[no_mangle]
pub unsafe extern "C" fn cJSONUtils_MergePatch(
    target: *mut cJSON,
    patch: *const cJSON,
) -> *mut cJSON {
    unimplemented!("cJSONUtils_MergePatch")
}

#[no_mangle]
pub unsafe extern "C" fn cJSONUtils_MergePatchCaseSensitive(
    target: *mut cJSON,
    patch: *const cJSON,
) -> *mut cJSON {
    unimplemented!("cJSONUtils_MergePatchCaseSensitive")
}

#[no_mangle]
pub unsafe extern "C" fn cJSONUtils_GenerateMergePatch(
    from: *mut cJSON,
    to: *mut cJSON,
) -> *mut cJSON {
    unimplemented!("cJSONUtils_GenerateMergePatch")
}

#[no_mangle]
pub unsafe extern "C" fn cJSONUtils_GenerateMergePatchCaseSensitive(
    from: *mut cJSON,
    to: *mut cJSON,
) -> *mut cJSON {
    unimplemented!("cJSONUtils_GenerateMergePatchCaseSensitive")
}

#[no_mangle]
pub unsafe extern "C" fn cJSONUtils_FindPointerFromObjectTo(
    object: *const cJSON,
    target: *const cJSON,
) -> *mut c_char {
    unimplemented!("cJSONUtils_FindPointerFromObjectTo")
}

#[no_mangle]
pub unsafe extern "C" fn cJSONUtils_SortObject(object: *mut cJSON) {
    unimplemented!("cJSONUtils_SortObject")
}

#[no_mangle]
pub unsafe extern "C" fn cJSONUtils_SortObjectCaseSensitive(object: *mut cJSON) {
    unimplemented!("cJSONUtils_SortObjectCaseSensitive")
}
