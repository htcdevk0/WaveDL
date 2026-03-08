#include <wvdl_api.h>

#include <gio/gio.h>
#include <glib.h>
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

 // Version 1.1.0
 
static int run_command_capture(char **argv, char **stdout_text, char **stderr_text, int *exit_code)
{
    GError *error = NULL;
    GSubprocess *proc = g_subprocess_newv(
        (const gchar *const *)argv,
        G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_PIPE,
        &error);

    if (!proc)
    {
        if (stdout_text)
            *stdout_text = NULL;
        if (stderr_text)
            *stderr_text = g_strdup(error ? error->message : "Failed to spawn process");
        if (exit_code)
            *exit_code = -1;
        if (error)
            g_error_free(error);
        return -1;
    }

    gchar *out = NULL;
    gchar *err = NULL;

    if (!g_subprocess_communicate_utf8(proc, NULL, NULL, &out, &err, &error))
    {
        if (stdout_text)
            *stdout_text = NULL;
        if (stderr_text)
            *stderr_text = g_strdup(error ? error->message : "Process communication failed");
        if (exit_code)
            *exit_code = -1;

        if (out)
            g_free(out);
        if (err)
            g_free(err);
        g_object_unref(proc);
        if (error)
            g_error_free(error);
        return -1;
    }

    if (stdout_text)
        *stdout_text = out;
    else if (out)
        g_free(out);

    if (stderr_text)
        *stderr_text = err;
    else if (err)
        g_free(err);

    if (exit_code)
        *exit_code = g_subprocess_get_exit_status(proc);

    g_object_unref(proc);
    return 0;
}

char *wvdl_fetch_json(const char *url)
{
    char *argv[] = {
        "yt-dlp",
        "--dump-single-json",
        "--no-warnings",
        "--no-playlist",
        (char *)url,
        NULL};

    char *stdout_text = NULL;
    char *stderr_text = NULL;
    int exit_code = -1;

    if (run_command_capture(argv, &stdout_text, &stderr_text, &exit_code) != 0)
    {
        g_free(stderr_text);
        return NULL;
    }

    g_free(stderr_text);

    if (exit_code != 0 || !stdout_text || !*stdout_text)
    {
        g_free(stdout_text);
        return NULL;
    }

    return stdout_text;
}

int wvdl_parse_video_info(const char *json_text, WvdlVideoInfo *info)
{
    if (!json_text || !info)
        return -1;

    memset(info, 0, sizeof(*info));

    cJSON *json = cJSON_Parse(json_text);
    if (!json)
        return -1;

    cJSON *title = cJSON_GetObjectItemCaseSensitive(json, "title");
    cJSON *uploader = cJSON_GetObjectItemCaseSensitive(json, "uploader");
    cJSON *duration = cJSON_GetObjectItemCaseSensitive(json, "duration");
    cJSON *thumbnail = cJSON_GetObjectItemCaseSensitive(json, "thumbnail");

    if (cJSON_IsString(title) && title->valuestring)
        g_strlcpy(info->title, title->valuestring, sizeof(info->title));
    else
        g_strlcpy(info->title, "Unknown title", sizeof(info->title));

    if (cJSON_IsString(uploader) && uploader->valuestring)
        g_strlcpy(info->uploader, uploader->valuestring, sizeof(info->uploader));
    else
        g_strlcpy(info->uploader, "Unknown channel", sizeof(info->uploader));

    if (cJSON_IsNumber(duration))
        info->duration = duration->valueint;
    else
        info->duration = 0;

    if (cJSON_IsString(thumbnail) && thumbnail->valuestring)
        g_strlcpy(info->thumbnail, thumbnail->valuestring, sizeof(info->thumbnail));
    else
        info->thumbnail[0] = '\0';

    cJSON_Delete(json);
    return 0;
}

int wvdl_get_preview_url(const char *url, char *out, size_t out_size)
{
    if (!url || !out || out_size == 0)
        return -1;

    const char *video_file = "/tmp/wavedl_video.mp4";

    char *argv[] = {
        "yt-dlp",
        "-f",
        "best[protocol=https][ext=mp4]/best[protocol=https]",
        "-o",
        (char *)video_file,
        "--force-overwrites",
        "--no-playlist",
        (char *)url,
        NULL};

    char *stdout_text = NULL;
    char *stderr_text = NULL;
    int exit_code = -1;

    if (run_command_capture(argv, &stdout_text, &stderr_text, &exit_code) != 0)
    {
        g_free(stdout_text);
        g_free(stderr_text);
        return -1;
    }

    g_free(stdout_text);
    g_free(stderr_text);

    if (exit_code != 0)
        return -1;

    g_strlcpy(out, video_file, out_size);
    return 0;
}

void wvdl_free(char *ptr)
{
    g_free(ptr);
}