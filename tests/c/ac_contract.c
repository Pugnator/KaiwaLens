/*
 * The Anki header claims to be a C API; this file is the proof, compiled as
 * C11 with the rest of the suite (#366). Before it existed the claim was
 * false: ac_types.h used `enum class`, which C rejects — verified by the
 * design review and reproduced before fixing. Types and declarations only;
 * nothing is called, so nothing links.
 */

#include "nihongo/anki/ankiconnect_api.h"
#include <stdint.h>

int32_t ac_contract_types_compile_as_c(void)
{
    AcErrorCode error = AC_OK;
    AcStatus status = AC_STATUS_UNKNOWN;
    AcLogLevel level = AC_LOG_ERROR;
    AcHandle handle = 0;

    AcStudyItem item = {0};
    AcNoteFields fields = {0};
    AcSessionConfig session = {0};
    AcResult result = {0};
    result.error_code = error; //-V1048

    AcProgressCallback progress = 0;
    AcLogCallback log = 0;

    (void)status;
    (void)level;
    (void)handle;
    (void)item;
    (void)fields;
    (void)session;
    (void)progress;
    (void)log;
    return (int32_t)result.error_code;
}
