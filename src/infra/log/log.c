/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <syslog.h>
#include "log.h"

void SyslogInit()
{
    openlog("HLC", LOG_CONS | LOG_NDELAY | LOG_PID, LOG_USER);
}
 
void SyslogFini()
{
    closelog();
}