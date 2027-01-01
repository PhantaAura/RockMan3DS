#pragma once
#ifndef REPORT_HOST
#define REPORT_HOST "rockman3ds-reports.phantaaura.workers.dev"
#endif
int report_post(const char *body,char receipt[13],int (*cancelled)(void));
