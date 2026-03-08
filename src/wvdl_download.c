#include <wvdl_download.h>

#include <gio/gio.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <cjson/cJSON.h>

/*
 * WaveDL - Internet video downloader
 * Copyright (C) 2026 WaveLinux / htcdevk0
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */

 // Version 1.0.0

static gboolean resolution_exists(const WvdlFormatList *list, const char *resolution)
{
    for (int i = 0; i < list->count; i++)
    {
        if (g_strcmp0(list->formats[i].resolution, resolution) == 0)
            return TRUE;
    }
    return FALSE;
}

int wvdl_extract_formats(const char *json_text, WvdlFormatList *list)
{
    if (!json_text || !list)
        return -1;

    cJSON *json = cJSON_Parse(json_text);
    if (!json)
        return -1;

    cJSON *formats = cJSON_GetObjectItemCaseSensitive(json, "formats");
    if (!cJSON_IsArray(formats))
    {
        cJSON_Delete(json);
        return -1;
    }

    list->count = 0;

    cJSON *format = NULL;
    cJSON_ArrayForEach(format, formats)
    {
        if (list->count >= WVDL_MAX_FORMATS)
            break;

        cJSON *format_id = cJSON_GetObjectItemCaseSensitive(format, "format_id");
        cJSON *height = cJSON_GetObjectItemCaseSensitive(format, "height");
        cJSON *ext = cJSON_GetObjectItemCaseSensitive(format, "ext");
        cJSON *vcodec = cJSON_GetObjectItemCaseSensitive(format, "vcodec");

        if (!cJSON_IsString(format_id) || !format_id->valuestring)
            continue;

        if (!cJSON_IsNumber(height) || height->valueint <= 0)
            continue;

        if (cJSON_IsString(vcodec) && vcodec->valuestring &&
            strcmp(vcodec->valuestring, "none") == 0)
            continue;

        char resolution[32];
        snprintf(resolution, sizeof(resolution), "%dp", height->valueint);

        if (resolution_exists(list, resolution))
            continue;

        WvdlFormat *f = &list->formats[list->count];

        g_strlcpy(f->format_id, format_id->valuestring, sizeof(f->format_id));
        g_strlcpy(f->resolution, resolution, sizeof(f->resolution));

        if (cJSON_IsString(ext) && ext->valuestring)
            g_strlcpy(f->ext, ext->valuestring, sizeof(f->ext));
        else
            f->ext[0] = '\0';

        list->count++;
    }

    cJSON_Delete(json);
    return list->count;
}

int wvdl_download_video(
    const char *url,
    const char *format_id,
    int download_video,
    int download_audio,
    const char *output_dir)
{
    if (!url || !*url || !output_dir || !*output_dir)
        return -1;

    GError *error = NULL;
    GSubprocess *proc = NULL;

    char output_template[1024];
    snprintf(output_template, sizeof(output_template),
             "%s/%%(title)s.%%(ext)s", output_dir);

    if (download_video && download_audio)
    {
        char format_expr[128];
        snprintf(format_expr, sizeof(format_expr), "%s+bestaudio", format_id);

        char *argv[] = {
            "yt-dlp",
            "-f",
            format_expr,
            "--merge-output-format",
            "mp4",
            "-o",
            output_template,
            (char *)url,
            NULL};

        proc = g_subprocess_newv(
            (const gchar *const *)argv,
            G_SUBPROCESS_FLAGS_NONE,
            &error);
    }
    else if (download_video)
    {
        char *argv[] = {
            "yt-dlp",
            "-f",
            (char *)format_id,
            "--no-audio",
            "-o",
            output_template,
            (char *)url,
            NULL};

        proc = g_subprocess_newv(
            (const gchar *const *)argv,
            G_SUBPROCESS_FLAGS_NONE,
            &error);
    }
    else if (download_audio)
    {
        char *argv[] = {
            "yt-dlp",
            "-f",
            "bestaudio",
            "-x",
            "--audio-format",
            "mp3",
            "-o",
            output_template,
            (char *)url,
            NULL};

        proc = g_subprocess_newv(
            (const gchar *const *)argv,
            G_SUBPROCESS_FLAGS_NONE,
            &error);
    }
    else
    {
        return -1;
    }

    if (!proc)
    {
        if (error)
            g_error_free(error);
        return -1;
    }

    gboolean ok = g_subprocess_wait_check(proc, NULL, &error);
    g_object_unref(proc);

    if (!ok)
    {
        if (error)
            g_error_free(error);
        return -1;
    }

    return 0;
}