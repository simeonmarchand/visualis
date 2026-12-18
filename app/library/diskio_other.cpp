#include "library/diskio.h"

// Disk I/O throttling on Windows and Linux comes when those platforms are taken on (D1).
bool throttleThreadDiskIo()
{
    return true;
}
