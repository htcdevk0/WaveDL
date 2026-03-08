#ifndef WVDL_API_H
#define WVDL_API_H

#include <stddef.h>

typedef struct
{
    char title[256];
    char uploader[256];
    int duration;
    char thumbnail[1024];
} WvdlVideoInfo;

char *wvdl_fetch_json(const char *url);
int wvdl_parse_video_info(const char *json_text, WvdlVideoInfo *info);
int wvdl_get_preview_url(const char *url, char *out, size_t out_size);
void wvdl_free(char *ptr);

#endif