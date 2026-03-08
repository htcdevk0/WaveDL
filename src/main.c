#include <wvdl_api.h>
#include <wvdl_download.h>
#include <wvdl_version.h>

#include <gtk/gtk.h>
#include <gio/gio.h>
#include <glib.h>
#include <stdio.h>
#include <string.h>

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

typedef struct
{
    GtkWidget *window;

    GtkWidget *url_entry;
    GtkWidget *quality_combo;
    GtkWidget *audio_check;
    GtkWidget *video_check;
    GtkWidget *progress_bar;

    GtkWidget *meta_box;
    GtkWidget *video_preview;

    GtkWidget *load_button;
    GtkWidget *download_button;

    char current_url[1024];
    guint pulse_timeout_id;
    gboolean busy;
} WvdlUI;

typedef struct
{
    WvdlUI *ui;
    char *url;
} FetchTask;

typedef struct
{
    WvdlUI *ui;
    int ok;
    char *error_message;
    WvdlVideoInfo info;
    WvdlFormatList formats;
    char preview_url[2048];
} FetchResult;

typedef struct
{
    WvdlUI *ui;
    char *url;
    char *format_id;
    int audio;
    int video;
    char *output_dir;
} DownloadTask;

typedef struct
{
    WvdlUI *ui;
    int ok;
    char *error_message;
} DownloadResult;

static void ensure_wavedl_dirs(void)
{
    const char *home = g_get_home_dir();

    char *base = g_build_filename(home, ".wavedl", NULL);
    char *temp = g_build_filename(home, ".wavedl", "temp", NULL);

    g_mkdir_with_parents(temp, 0755);

    g_free(base);
    g_free(temp);
}

/* ---------------- helpers ---------------- */

static void clear_box(GtkWidget *box)
{
    GtkWidget *child = gtk_widget_get_first_child(box);
    while (child)
    {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_box_remove(GTK_BOX(box), child);
        child = next;
    }
}

static GtkWidget *make_meta_label(const char *text, gboolean bold)
{
    GtkWidget *label = gtk_label_new(NULL);

    if (bold)
    {
        char *markup = g_markup_printf_escaped("<b>%s</b>", text ? text : "");
        gtk_label_set_markup(GTK_LABEL(label), markup);
        g_free(markup);
    }
    else
    {
        gtk_label_set_text(GTK_LABEL(label), text ? text : "");
    }

    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);

    return label;
}

static char *ask_download_folder(GtkWindow *parent)
{
    GtkFileChooserNative *dialog =
        gtk_file_chooser_native_new(
            "Choose download folder",
            parent,
            GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER,
            "Select",
            "Cancel");

    gtk_native_dialog_show(GTK_NATIVE_DIALOG(dialog));

    GMainContext *context = g_main_context_default();
    while (gtk_native_dialog_get_visible(GTK_NATIVE_DIALOG(dialog)))
        g_main_context_iteration(context, TRUE);

    GFile *file = gtk_file_chooser_get_file(GTK_FILE_CHOOSER(dialog));

    char *result = NULL;

    if (file)
    {
        result = g_file_get_path(file);
        g_object_unref(file);
    }

    g_object_unref(dialog);

    return result;
}

static char *format_duration_string(int seconds)
{
    int h = seconds / 3600;
    int m = (seconds % 3600) / 60;
    int s = seconds % 60;

    if (h > 0)
        return g_strdup_printf("Duration: %02d:%02d:%02d", h, m, s);

    return g_strdup_printf("Duration: %02d:%02d", m, s);
}

static gboolean pulse_progress_cb(gpointer data)
{
    WvdlUI *ui = data;

    if (!ui->busy)
        return G_SOURCE_REMOVE;

    gtk_progress_bar_pulse(GTK_PROGRESS_BAR(ui->progress_bar));
    return G_SOURCE_CONTINUE;
}

static void start_busy(WvdlUI *ui, const char *text)
{
    ui->busy = TRUE;

    gtk_widget_set_sensitive(ui->load_button, FALSE);
    gtk_widget_set_sensitive(ui->download_button, FALSE);

    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(ui->progress_bar), 0.0);
    gtk_progress_bar_set_show_text(GTK_PROGRESS_BAR(ui->progress_bar), TRUE);
    gtk_progress_bar_set_text(GTK_PROGRESS_BAR(ui->progress_bar), text);

    if (ui->pulse_timeout_id == 0)
        ui->pulse_timeout_id = g_timeout_add(100, pulse_progress_cb, ui);
}

static void stop_busy(WvdlUI *ui, const char *text, double fraction)
{
    ui->busy = FALSE;

    if (ui->pulse_timeout_id != 0)
    {
        g_source_remove(ui->pulse_timeout_id);
        ui->pulse_timeout_id = 0;
    }

    gtk_widget_set_sensitive(ui->load_button, TRUE);
    gtk_widget_set_sensitive(ui->download_button, TRUE);

    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(ui->progress_bar), fraction);
    gtk_progress_bar_set_text(GTK_PROGRESS_BAR(ui->progress_bar), text);
}

static void set_error_preview(WvdlUI *ui, const char *message)
{
    clear_box(ui->meta_box);
    gtk_box_append(GTK_BOX(ui->meta_box), make_meta_label(message, FALSE));
    gtk_video_set_file(GTK_VIDEO(ui->video_preview), NULL);
}

/* ---------------- fetch thread ---------------- */

static gpointer fetch_info_worker(gpointer data)
{
    FetchTask *task = data;
    FetchResult *result = g_new0(FetchResult, 1);
    result->ui = task->ui;
    result->ok = 0;

    char *json = wvdl_fetch_json(task->url);
    if (!json)
    {
        result->error_message = g_strdup("Invalid link or yt-dlp could not read this video.");
        goto done;
    }

    if (wvdl_parse_video_info(json, &result->info) != 0)
    {
        result->error_message = g_strdup("Failed to parse video information.");
        wvdl_free(json);
        goto done;
    }

    if (wvdl_extract_formats(json, &result->formats) <= 0)
    {
        result->error_message = g_strdup("No valid video formats were found.");
        wvdl_free(json);
        goto done;
    }

    if (wvdl_get_preview_url(task->url, result->preview_url, sizeof(result->preview_url)) != 0)
    {
        result->preview_url[0] = '\0';
    }

    result->ok = 1;
    wvdl_free(json);

done:
    g_free(task->url);
    g_free(task);

    g_idle_add_full(G_PRIORITY_DEFAULT, (GSourceFunc)(gpointer)({
                        gboolean _fn(gpointer user_data)
                        {
                            FetchResult *r = user_data;
                            WvdlUI *ui = r->ui;

                            gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(ui->quality_combo));

                            clear_box(ui->meta_box);

                            if (!r->ok)
                            {
                                set_error_preview(ui, r->error_message ? r->error_message : "Failed to load video.");
                                stop_busy(ui, "Failed", 0.0);
                                g_free(r->error_message);
                                g_free(r);
                                return G_SOURCE_REMOVE;
                            }

                            gtk_box_append(GTK_BOX(ui->meta_box), make_meta_label(r->info.title, TRUE));

                            char *channel_text = g_strdup_printf("Channel: %s", r->info.uploader);
                            gtk_box_append(GTK_BOX(ui->meta_box), make_meta_label(channel_text, FALSE));
                            g_free(channel_text);

                            char *duration_text = format_duration_string(r->info.duration);
                            gtk_box_append(GTK_BOX(ui->meta_box), make_meta_label(duration_text, FALSE));
                            g_free(duration_text);

                            for (int i = 0; i < r->formats.count; i++)
                            {
                                char visible_text[64];
                                snprintf(
                                    visible_text,
                                    sizeof(visible_text),
                                    "%s (%s)",
                                    r->formats.formats[i].resolution,
                                    r->formats.formats[i].ext[0] ? r->formats.formats[i].ext : "video");

                                gtk_combo_box_text_append(
                                    GTK_COMBO_BOX_TEXT(ui->quality_combo),
                                    r->formats.formats[i].format_id,
                                    visible_text);
                            }

                            gtk_combo_box_set_active(GTK_COMBO_BOX(ui->quality_combo), 0);

                            if (r->preview_url[0])
                            {
                                gtk_video_set_file(GTK_VIDEO(ui->video_preview), NULL);
                                gtk_video_set_filename(GTK_VIDEO(ui->video_preview), r->preview_url);
                            }
                            else
                            {
                                gtk_video_set_file(GTK_VIDEO(ui->video_preview), NULL);
                            }

                            stop_busy(ui, "Loaded", 1.0);

                            g_free(r->error_message);
                            g_free(r);
                            return G_SOURCE_REMOVE;
                        }
                        _fn;
                    }),
                    result, NULL);

    return NULL;
}

/* ---------------- download thread ---------------- */

static gpointer download_worker(gpointer data)
{
    DownloadTask *task = data;
    DownloadResult *result = g_new0(DownloadResult, 1);
    result->ui = task->ui;

    int rc = wvdl_download_video(
        task->url,
        task->format_id,
        task->video,
        task->audio,
        task->output_dir);

    if (rc == 0)
    {
        result->ok = 1;
    }
    else
    {
        result->ok = 0;
        result->error_message = g_strdup("Download failed. Check yt-dlp/ffmpeg and the selected format.");
    }

    g_free(task->url);
    g_free(task->format_id);
    g_free(task->output_dir);
    g_free(task);

    g_idle_add_full(G_PRIORITY_DEFAULT, (GSourceFunc)(gpointer)({
                        gboolean _fn(gpointer user_data)
                        {
                            DownloadResult *r = user_data;

                            if (r->ok)
                                stop_busy(r->ui, "Download finished", 1.0);
                            else
                                stop_busy(r->ui, r->error_message ? r->error_message : "Download failed", 0.0);

                            g_free(r->error_message);
                            g_free(r);
                            return G_SOURCE_REMOVE;
                        }
                        _fn;
                    }),
                    result, NULL);

    return NULL;
}

/* ---------------- callbacks ---------------- */

static void fetch_video_info(GtkButton *btn, gpointer data)
{
    (void)btn;

    WvdlUI *ui = data;
    const char *url = gtk_editable_get_text(GTK_EDITABLE(ui->url_entry));

    if (!url || !*url)
    {
        stop_busy(ui, "Paste a valid URL first", 0.0);
        return;
    }

    g_strlcpy(ui->current_url, url, sizeof(ui->current_url));

    FetchTask *task = g_new0(FetchTask, 1);
    task->ui = ui;
    task->url = g_strdup(url);

    start_busy(ui, "Loading video info...");
    g_thread_new("wvdl-fetch", fetch_info_worker, task);
}

static void start_download(GtkButton *btn, gpointer data)
{
    (void)btn;

    WvdlUI *ui = data;

    char *folder = ask_download_folder(GTK_WINDOW(ui->window));

    if (!folder)
    {
        stop_busy(ui, "Download cancelled", 0.0);
        return;
    }

    const char *format =
        gtk_combo_box_get_active_id(GTK_COMBO_BOX(ui->quality_combo));

    if (!ui->current_url[0])
    {
        stop_busy(ui, "Load a video first", 0.0);
        return;
    }

    if (!format)
    {
        stop_busy(ui, "Select a format first", 0.0);
        return;
    }

    int audio =
        gtk_check_button_get_active(GTK_CHECK_BUTTON(ui->audio_check));

    int video =
        gtk_check_button_get_active(GTK_CHECK_BUTTON(ui->video_check));

    if (!audio && !video)
    {
        stop_busy(ui, "Select audio and/or video", 0.0);
        return;
    }

    DownloadTask *task = g_new0(DownloadTask, 1);
    task->ui = ui;
    task->url = g_strdup(ui->current_url);
    task->format_id = g_strdup(format);
    task->audio = audio;
    task->video = video;
    task->output_dir = folder;

    start_busy(ui, "Downloading...");
    g_thread_new("wvdl-download", download_worker, task);
}

/* ---------------- interface ---------------- */

static void activate(GtkApplication *app, gpointer data)
{
    (void)data;
    const char *version = WVDL_VERSION_STRING;

    GtkWidget *window;
    GtkWidget *main_box;

    GtkWidget *url_area;
    GtkWidget *url_entry;
    GtkWidget *paste_button;

    GtkWidget *middle_row;
    GtkWidget *preview_area;
    GtkWidget *right_panel;

    GtkWidget *meta_box;

    GtkWidget *quality_box;
    GtkWidget *quality_combo;

    GtkWidget *options_box;
    GtkWidget *audio_check;
    GtkWidget *video_check;

    GtkWidget *version_label;

    GtkWidget *progress_bar;
    GtkWidget *download_button;
    GtkWidget *video_preview;

    WvdlUI *ui = g_new0(WvdlUI, 1);

    window = gtk_application_window_new(app);

    gtk_window_set_title(GTK_WINDOW(window), "WaveDL");
    gtk_window_set_default_size(GTK_WINDOW(window), 520, 380);
    gtk_window_set_resizable(GTK_WINDOW(window), FALSE);

    main_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_top(main_box, 10);
    gtk_widget_set_margin_bottom(main_box, 10);
    gtk_widget_set_margin_start(main_box, 10);
    gtk_widget_set_margin_end(main_box, 10);
    gtk_window_set_child(GTK_WINDOW(window), main_box);

    /* URL */
    url_area = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);

    url_entry = gtk_entry_new();
    gtk_widget_set_hexpand(url_entry, TRUE);
    gtk_entry_set_placeholder_text(GTK_ENTRY(url_entry), "Paste video URL here...");

    paste_button = gtk_button_new_with_label("Load");

    gtk_box_append(GTK_BOX(url_area), url_entry);
    gtk_box_append(GTK_BOX(url_area), paste_button);
    gtk_box_append(GTK_BOX(main_box), url_area);

    /* middle content */
    middle_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_set_vexpand(middle_row, TRUE);
    gtk_box_append(GTK_BOX(main_box), middle_row);

    /* left preview area */
    preview_area = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_size_request(preview_area, 240, 180);

    video_preview = gtk_video_new();
    gtk_widget_set_size_request(video_preview, 240, 135);
    gtk_video_set_autoplay(GTK_VIDEO(video_preview), TRUE);
    gtk_video_set_loop(GTK_VIDEO(video_preview), TRUE);

    meta_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);

    gtk_box_append(GTK_BOX(preview_area), video_preview);
    gtk_box_append(GTK_BOX(preview_area), meta_box);

    /* right controls */
    right_panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_hexpand(right_panel, TRUE);

    quality_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_append(GTK_BOX(quality_box), gtk_label_new("Quality:"));

    quality_combo = gtk_combo_box_text_new();
    gtk_widget_set_hexpand(quality_combo, TRUE);
    gtk_box_append(GTK_BOX(quality_box), quality_combo);

    options_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);

    audio_check = gtk_check_button_new_with_label("Download Audio");
    video_check = gtk_check_button_new_with_label("Download Video");

    gtk_check_button_set_active(GTK_CHECK_BUTTON(audio_check), TRUE);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(video_check), TRUE);

    gtk_box_append(GTK_BOX(options_box), audio_check);
    gtk_box_append(GTK_BOX(options_box), video_check);

    gtk_box_append(GTK_BOX(right_panel), quality_box);
    gtk_box_append(GTK_BOX(right_panel), options_box);

    gtk_box_append(GTK_BOX(middle_row), preview_area);
    gtk_box_append(GTK_BOX(middle_row), right_panel);

    GtkWidget *progress_overlay = gtk_overlay_new();

    progress_bar = gtk_progress_bar_new();
    gtk_progress_bar_set_show_text(GTK_PROGRESS_BAR(progress_bar), TRUE);

    gtk_overlay_set_child(GTK_OVERLAY(progress_overlay), progress_bar);

    version_label = gtk_label_new(NULL);

    char version_markup[128];
    snprintf(
        version_markup,
        sizeof(version_markup),
        "<span size='x-small' foreground='#888888'>%s</span>",
        WVDL_VERSION_STRING);

    gtk_label_set_markup(GTK_LABEL(version_label), version_markup);

    gtk_widget_set_halign(version_label, GTK_ALIGN_START);
    gtk_widget_set_valign(version_label, GTK_ALIGN_CENTER);

    gtk_widget_set_margin_start(version_label, 6);
    gtk_widget_set_margin_bottom(version_label, 5);

    gtk_overlay_add_overlay(GTK_OVERLAY(progress_overlay), version_label);

    gtk_box_append(GTK_BOX(main_box), progress_overlay);

    /* download */
    download_button = gtk_button_new_with_label("Download");
    gtk_widget_set_size_request(download_button, -1, 40);
    gtk_box_append(GTK_BOX(main_box), download_button);

    /* save widgets */
    ui->window = window;
    ui->url_entry = url_entry;
    ui->quality_combo = quality_combo;
    ui->audio_check = audio_check;
    ui->video_check = video_check;
    ui->progress_bar = progress_bar;
    ui->meta_box = meta_box;
    ui->video_preview = video_preview;
    ui->load_button = paste_button;
    ui->download_button = download_button;
    ui->current_url[0] = '\0';
    ui->pulse_timeout_id = 0;
    ui->busy = FALSE;

    gtk_box_append(GTK_BOX(meta_box), make_meta_label("Load a video to preview it here.", FALSE));

    /* events */
    g_signal_connect(paste_button, "clicked", G_CALLBACK(fetch_video_info), ui);
    g_signal_connect(download_button, "clicked", G_CALLBACK(start_download), ui);

    gtk_window_present(GTK_WINDOW(window));
}

int main(int argc, char **argv)
{
    ensure_wavedl_dirs();
    
    argc = 1;
    argv[1] = NULL;

    GtkApplication *app = gtk_application_new(
        "org.wavelinux.wavedl",
        G_APPLICATION_NON_UNIQUE);

    g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);
    int status = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);

    return status;
}