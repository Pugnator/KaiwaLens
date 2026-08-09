#include <cstdlib>
#include <cstring>
#include "logger/log.hpp"

void xmlFreeFuncEx(void *mem)
{
    free(mem);
}

void *xmlMallocFuncEx(size_t size)
{
    errno = 0;
    void *p = malloc(size);
    if (p == nullptr)
    {
        perror("Malloc error: ");
        LOG_DEBUG("Fatal: failed to allocate {0} bytes.\n", size);
        return nullptr;
    }
    return p;
}

void *xmlReallocFuncEx(void *mem, size_t size)
{
    void *new_p = realloc(mem, size);
    if (new_p == nullptr)
    {
        LOG_DEBUG("Fatal: failed to reallocate {0} bytes.\n", size);
        free(mem);
        return nullptr;
    }
    mem = new_p;
    return mem;
}

char *xmlStrdupFuncEx(const char *str)
{
    return strdup(str);
}