#include "library/diskio.h"

#include <QLoggingCategory>

#include <cerrno>
#include <cstring>
#include <sys/resource.h>

Q_LOGGING_CATEGORY(lcDiskIo, "visualis.diskio")

bool throttleThreadDiskIo()
{
    if (setiopolicy_np(IOPOL_TYPE_DISK, IOPOL_SCOPE_THREAD, IOPOL_THROTTLE) == 0)
        return true;
    const int err = errno;
    char message[128] = {};
    if (strerror_r(err, message, sizeof(message)) == 0)
        qCWarning(lcDiskIo).noquote() << "failed to throttle thread disk I/O:" << message;
    else
        qCWarning(lcDiskIo) << "failed to throttle thread disk I/O: errno" << err;
    return false;
}
