#pragma once

char *xmlStrdupFuncEx(const char *str);
void *xmlReallocFuncEx(void *mem, size_t size);
void *xmlMallocFuncEx(size_t size);
void xmlFreeFuncEx(void *mem);