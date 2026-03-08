#ifndef WVDL_DOWNLOAD_H
#define WVDL_DOWNLOAD_H

#define WVDL_MAX_FORMATS 64

typedef struct
{
    char format_id[32];
    char resolution[32];
    char ext[16];
} WvdlFormat;

typedef struct
{
    WvdlFormat formats[WVDL_MAX_FORMATS];
    int count;
} WvdlFormatList;

int wvdl_extract_formats(const char *json_text, WvdlFormatList *list);

int wvdl_download_video(
    const char *url,
    const char *format_id,
    int download_video,
    int download_audio,
    const char *output_dir);

#endif