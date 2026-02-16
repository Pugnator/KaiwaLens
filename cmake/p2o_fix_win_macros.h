// cmake/p2o_fix_win_macros.h
// Fix Windows macro conflicts with protobuf/onnx generated code.
// The OPTIONAL macro (defined in minwindef.h as empty) collides with
// onnx::TypeProto::OPTIONAL enum values in protobuf-generated headers.
#ifdef _WIN32
#  ifdef OPTIONAL
#    undef OPTIONAL
#  endif
#endif
