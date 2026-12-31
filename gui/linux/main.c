/*****
 *
 * Description: Graphical program for Linux and FreeBSD
 *
 * Copyright (c) 2026, Ron Dilley
 * All rights reserved.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 ****/
/****
 *
 * One window with the list of templates, and the lines of one template below
 * it. gui/core/model.c does the work. A job runs in a worker thread, and the
 * thread talks to the window only with atomic numbers and one idle function,
 * so it never waits for the window.
 *
 * Log data and file names come from anybody. All of them go through safeText()
 * before GTK gets them, and no widget here uses markup for them.
 *
 ****/

#include <adwaita.h>

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../../include/libtmpltr.h"
#include "../core/model.h"

/****
 *
 * defines
 *
 ****/

#define APP_NAME "tmpltr"
#define APP_ID "com.uberadmin.tmpltr"
#define WEB_SITE "http://www.uberadmin.com/Projects/tmpltr/"

#define PROGRESS_DELAY 100
#define FILTER_DELAY 200

/* most bytes of one text in a list or in the details */
#define CELL_BYTES 1024
#define DETAIL_BYTES 65536

#define SHOWN_ERRORS 8

#define COLUMNS 3
#define NO_ROW GTK_INVALID_LIST_POSITION

/****
 *
 * list model
 *
 * Only the number of rows. The cells read the text from the results when they
 * come on the screen, so a row that nobody looks at uses no memory in GTK.
 *
 ****/

#define ROWS_TYPE (rows_get_type())
G_DECLARE_FINAL_TYPE(Rows, rows, TMPLTR, ROWS, GObject)

struct _Rows {
  GObject parent;
  guint count;
};

static GType rowsItemType(GListModel *model)
{
  (void)model;
  return G_TYPE_OBJECT;
}

static guint rowsCount(GListModel *model)
{
  return TMPLTR_ROWS(model)->count;
}

static gpointer rowsItem(GListModel *model, guint position)
{
  return position < TMPLTR_ROWS(model)->count ? g_object_new(G_TYPE_OBJECT, NULL) : NULL;
}

static void rowsInterface(GListModelInterface *iface)
{
  iface->get_item_type = rowsItemType;
  iface->get_n_items = rowsCount;
  iface->get_item = rowsItem;
}

G_DEFINE_FINAL_TYPE_WITH_CODE(Rows, rows, G_TYPE_OBJECT,
                              G_IMPLEMENT_INTERFACE(G_TYPE_LIST_MODEL, rowsInterface))

static void rows_init(Rows *rows)
{
  (void)rows;
}

static void rows_class_init(RowsClass *class)
{
  (void)class;
}

/* all rows are new, and none is selected */
static void rowsReplace(Rows *rows, size_t count)
{
  guint before = rows->count;

  rows->count = (guint)MIN(count, (size_t)INT_MAX);
  g_list_model_items_changed(G_LIST_MODEL(rows), 0, before, rows->count);
}

/****
 *
 * global variables, only the window thread uses them, except for stop, lines
 * and bytes
 *
 ****/

/* the ignore list before a step, for undo */
typedef struct {
  size_t count;
  int changed;
} batch_t;

static struct {
  AdwApplication *application;
  GtkWindow *window;
  GtkWidget *title, *run, *filter, *listStack, *placeholder, *list, *menu, *tabs, *linesTitle;
  GtkWidget *linesStack, *lineList, *status, *progress;
  GtkTextBuffer *details;
  Rows *rows, *lineRows;
  GtkSelectionModel *selection, *lineSelection;
  GtkColumnViewColumn *columns[COLUMNS];

  guint current;    /* row that the details show, NO_ROW if there is none */
  int sortColumn, descending;

  options_t options;
  textList_t files;
  textList_t ignore;
  GArray *batches;
  size_t ignoreUsed; /* entries that the library used for the results */
  int ignoreChanged; /* the list is not saved */
  char *ignorePath;

  job_t *results;   /* templates */
  job_t *matches;   /* lines of one template */
  view_t view;

  GThread *thread;  /* NULL if there is no work */
  job_t *job;       /* belongs to the thread */
  guint timer;
  int matching;     /* the work is to find lines */
  int closing;
  int dialogs;      /* open dialogs, commands wait until there are none */
  int fileDialog;
  void (*next)(void); /* after the user saved the ignore list or not */
  uint64_t totalBytes;
  atomic_int stop;
  atomic_uint_fast64_t lines, bytes;
} app;

/****
 *
 * text
 *
 ****/

/* for log data and file names, use free() */
static char *safe(const char *text, size_t max)
{
  char *copy = safeText(text, max);

  return copy != NULL ? copy : g_strdup("(not sufficient memory)");
}

static void appendSafe(GString *buffer, const char *text, size_t max)
{
  char *copy = safe(text, max);

  g_string_append(buffer, copy);
  free(copy);
}

/* a number with the separators of the locale */
static void appendNumber(GString *buffer, uint64_t value)
{
  g_string_append_printf(buffer, "%'" PRIu64, value);
}

/****
 *
 * messages
 *
 ****/

static void updateCommands(void);

static void dialogClosed(void)
{
  app.dialogs--;
  updateCommands();
}

static void presentDialog(AdwDialog *dialog)
{
  app.dialogs++;
  updateCommands();
  g_signal_connect(dialog, "closed", G_CALLBACK(dialogClosed), NULL);
  adw_dialog_present(dialog, GTK_WIDGET(app.window));
}

static AdwAlertDialog *newMessage(const char *heading, const char *body)
{
  AdwAlertDialog *dialog = ADW_ALERT_DIALOG(adw_alert_dialog_new(heading, body));

  adw_alert_dialog_add_response(dialog, "close", "_Close");
  return dialog;
}

static void message(const char *heading, const char *body)
{
  presentDialog(ADW_DIALOG(newMessage(heading, body)));
}

static void noMemory(void)
{
  message("Not sufficient memory", "There is not sufficient memory for this operation.");
}

static void fileError(const char *what, const char *path, int error)
{
  GString *buffer = g_string_new(NULL);

  appendSafe(buffer, path, 0);
  g_string_append_printf(buffer, "\n%s", g_strerror(error));
  message(what, buffer->str);
  g_string_free(buffer, TRUE);
}

/****
 *
 * window state
 *
 ****/

static void showTitle(void)
{
  GString *buffer = g_string_new(NULL);

  if (app.files.count > 0)
  {
    char *name = g_path_get_basename(app.files.items[0]);

    appendSafe(buffer, name, CELL_BYTES);
    g_free(name);
    if (app.files.count > 1)
    {
      g_string_append(buffer, " and ");
      appendNumber(buffer, app.files.count - 1);
      g_string_append(buffer, " more");
    }
  }
  adw_window_title_set_subtitle(ADW_WINDOW_TITLE(app.title), buffer->str);
  if (buffer->len > 0)
    g_string_append(buffer, " - ");
  g_string_append(buffer, APP_NAME);
  gtk_window_set_title(app.window, buffer->str);
  g_string_free(buffer, TRUE);
}

static void showStatus(void)
{
  GString *buffer = g_string_new(NULL);

  if (app.thread != NULL)
  {
    g_string_append(buffer, atomic_load(&app.stop) ? "Stopping: " :
                            app.matching ? "Finding lines: " : "Analyzing: ");
    appendNumber(buffer, atomic_load(&app.lines));
    g_string_append(buffer, " lines");
  }
  else if (app.results != NULL)
  {
    size_t i, ignored = 0;

    for (i = 0; i < app.results->row_count; i++)
      ignored += app.results->rows[i].ignored != 0;
    if (app.results->cancelled)
      g_string_append(buffer, "STOPPED, not complete  |  ");
    if (app.results->dropped > 0)
    {
      g_string_append(buffer, "LIMIT: ");
      appendNumber(buffer, app.results->dropped);
      g_string_append(buffer, " lines are not in the list  |  ");
    }
    appendNumber(buffer, app.results->line_count);
    g_string_append(buffer, " lines  |  ");
    appendNumber(buffer, app.results->row_count);
    g_string_append(buffer, " templates  |  ");
    appendNumber(buffer, app.view.count);
    g_string_append(buffer, " shown  |  ");
    appendNumber(buffer, ignored);
    g_string_append(buffer, " ignored now  |  ");
    appendNumber(buffer, app.ignore.count);
    g_string_append(buffer, app.ignoreChanged ? " in ignore list (not saved)" : " in ignore list");
    /* the library did not collect these templates */
    if (app.ignore.count < app.ignoreUsed)
      g_string_append(buffer, "  |  Ignore list changed, press F5");
  }
  else
  {
    g_string_append(buffer, "Ready");
    if (app.ignore.count > 0)
    {
      g_string_append(buffer, "  |  ");
      appendNumber(buffer, app.ignore.count);
      g_string_append(buffer, " in ignore list");
    }
  }
  gtk_label_set_text(GTK_LABEL(app.status), buffer->str);
  gtk_widget_set_tooltip_text(app.status, buffer->str);
  g_string_free(buffer, TRUE);
}

static void enableCommand(const char *name, int enabled)
{
  GAction *action = g_action_map_lookup_action(G_ACTION_MAP(app.window), name);

  g_simple_action_set_enabled(G_SIMPLE_ACTION(action), enabled);
}

static int hasSelection(GtkSelectionModel *selection)
{
  GtkBitset *selected = gtk_selection_model_get_selection(selection);
  int ret = !gtk_bitset_is_empty(selected);

  gtk_bitset_unref(selected);
  return ret;
}

static void updateCommands(void)
{
  int working = app.thread != NULL, ready = app.dialogs == 0, idle = ready && !working;
  int selected = hasSelection(app.selection);
  int list = app.ignore.count > 0 || app.ignoreChanged;

  enableCommand("open", idle);
  enableCommand("add", idle);
  enableCommand("run", idle && app.files.count > 0);
  enableCommand("stop", working && !atomic_load(&app.stop));
  enableCommand("cluster", idle);
  enableCommand("greedy", idle);
  enableCommand("settings", idle);
  enableCommand("load-ignore", idle);
  enableCommand("save-ignore", ready && list);
  enableCommand("save-ignore-as", ready && list);
  enableCommand("export", idle && app.view.count > 0);
  enableCommand("ignore", idle && selected);
  enableCommand("undo-ignore", idle && app.batches->len > 0);
  enableCommand("clear-ignore", idle && app.ignore.count > 0);
  enableCommand("show-lines", idle && selected);
  enableCommand("copy", ready && selected);
  enableCommand("copy-lines", ready && hasSelection(app.lineSelection));
  enableCommand("find", ready);
  enableCommand("fields", ready);
  enableCommand("about", ready);

  gtk_button_set_label(GTK_BUTTON(app.run), working ? "_Stop" : "_Run");
  gtk_actionable_set_action_name(GTK_ACTIONABLE(app.run), working ? "win.stop" : "win.run");
  gtk_widget_set_visible(app.progress, working);
}

/* an empty list tells the user what to do */
static void showPlaceholders(void)
{
  AdwStatusPage *page = ADW_STATUS_PAGE(app.placeholder);
  const char *title = "Open logs", *text = "Drop log files here, or select Open.";

  if (app.results != NULL && app.results->row_count > 0)
  {
    title = "No templates to show";
    text = "The filter and the ignore list hide all of the templates.";
  }
  else if (app.results != NULL)
  {
    title = "No new templates";
    text = "There are no new templates in these logs.";
  }
  else if (app.thread != NULL)
  {
    title = "Analyzing";
    text = NULL;
  }
  adw_status_page_set_title(page, title);
  adw_status_page_set_description(page, text);
  gtk_stack_set_visible_child_name(GTK_STACK(app.listStack), app.view.count > 0 ? "list" : "empty");
  gtk_stack_set_visible_child_name(GTK_STACK(app.linesStack),
                                   app.matches != NULL && app.matches->lines.count > 0 ? "list" : "empty");
}

static row_t *currentRow(void)
{
  return app.current < app.view.count ? app.view.rows[app.current] : NULL;
}

static void addDetail(const char *title, const char *text)
{
  GtkTextIter end;
  char *copy = safe(text, DETAIL_BYTES);

  gtk_text_buffer_get_end_iter(app.details, &end);
  if (gtk_text_iter_get_offset(&end) > 0)
    gtk_text_buffer_insert(app.details, &end, "\n\n", -1);
  gtk_text_buffer_insert_with_tags_by_name(app.details, &end, title, -1, "title", NULL);
  gtk_text_buffer_insert(app.details, &end, "\n", -1);
  gtk_text_buffer_insert(app.details, &end, copy, -1);
  free(copy);
}

static void showDetails(void)
{
  const row_t *row = currentRow();
  GString *count;

  gtk_text_buffer_set_text(app.details, "", 0);
  if (row == NULL)
    return;
  count = g_string_new(NULL);
  appendNumber(count, row->count);
  addDetail("Lines", count->str);
  g_string_free(count, TRUE);
  if (row->clustered != NULL)
    addDetail("Clustered", row->clustered);
  addDetail("Template", row->pattern);
  addDetail("First line", row->sample);
  if (strlen(rowTemplate(row)) > DETAIL_BYTES || strlen(row->pattern) > DETAIL_BYTES)
    addDetail("Note", "This template is too long to show in full. Export it to see all of it.");
}

/* the details show the row that the user selected last */
static void onSelectionChanged(GtkSelectionModel *selection, guint position, guint count)
{
  GtkBitset *selected = gtk_selection_model_get_selection(selection);

  if (gtk_bitset_is_empty(selected))
    app.current = NO_ROW;
  else if (count == 1 && gtk_bitset_contains(selected, position))
    app.current = position;
  else if (gtk_bitset_get_size(selected) == 1 || !gtk_bitset_contains(selected, app.current))
    app.current = gtk_bitset_get_minimum(selected);
  gtk_bitset_unref(selected);
  showDetails();
  updateCommands();
}

static void selectRow(guint position, int focus)
{
  if (position >= app.view.count)
    return;
  gtk_selection_model_select_item(app.selection, position, TRUE);
  gtk_column_view_scroll_to(GTK_COLUMN_VIEW(app.list), position, NULL,
                            focus ? GTK_LIST_SCROLL_FOCUS : GTK_LIST_SCROLL_NONE, NULL);
}

static int hasFocus(GtkWidget *widget)
{
  GtkWidget *focus = gtk_window_get_focus(app.window);

  return focus != NULL && (focus == widget || gtk_widget_is_ancestor(focus, widget));
}

/* make the list again after a change of the results, the filter or the order */
static void refreshView(void)
{
  const row_t *row = currentRow();
  int focus = hasFocus(app.list);
  size_t i;

  if (!viewUpdate(&app.view, app.results, gtk_editable_get_text(GTK_EDITABLE(app.filter)),
                  app.sortColumn, app.descending))
    noMemory();

  app.current = NO_ROW;
  rowsReplace(app.rows, app.view.count);
  showPlaceholders();
  for (i = 0; row != NULL && i < app.view.count; i++)
    if (app.view.rows[i] == row)
    {
      selectRow((guint)i, focus);
      break;
    }
  showDetails();
  showStatus();
  updateCommands();
}

static void setMatches(job_t *job)
{
  GString *title = g_string_new("Matching lines");

  rowsReplace(app.lineRows, 0);
  jobFree(app.matches);
  app.matches = job;
  if (job != NULL)
  {
    g_string_append(title, " (");
    if (job->matches > job->lines.count)
    {
      g_string_append(title, "first ");
      appendNumber(title, job->lines.count);
      g_string_append(title, " of ");
    }
    appendNumber(title, job->matches);
    g_string_append(title, job->cancelled ? ", stopped)" : ")");
    rowsReplace(app.lineRows, job->lines.count);
  }
  gtk_label_set_text(GTK_LABEL(app.linesTitle), title->str);
  g_string_free(title, TRUE);
  showPlaceholders();
}

/****
 *
 * jobs
 *
 ****/

/* these two run in the worker thread */
static int onProgress(uint64_t lines, uint64_t bytes, void *user)
{
  (void)user;
  atomic_store_explicit(&app.lines, lines, memory_order_relaxed);
  atomic_store_explicit(&app.bytes, bytes, memory_order_relaxed);
  return atomic_load_explicit(&app.stop, memory_order_relaxed);
}

static gboolean jobDone(gpointer user);

static gpointer worker(gpointer job)
{
  jobRun(job);
  g_idle_add(jobDone, NULL);
  return NULL;
}

static uint64_t filesSize(const textList_t *files)
{
  uint64_t total = 0;
  struct stat info;
  size_t i;

  for (i = 0; i < files->count; i++)
    if (stat(files->items[i], &info) == 0)
      total += (uint64_t)info.st_size;
  return total;
}

static gboolean onTimer(gpointer user)
{
  uint64_t bytes = atomic_load(&app.bytes);

  (void)user;
  if (app.totalBytes > 0)
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(app.progress),
                                  MIN(1.0, (double)bytes / (double)app.totalBytes));
  showStatus();
  return G_SOURCE_CONTINUE;
}

/* the job belongs to the thread, or is free if this function returns FALSE */
static int startJob(job_t *job)
{
  GError *error = NULL;

  job->progress = onProgress;
  app.matching = job->match != NULL;
  app.totalBytes = filesSize(&job->files);
  atomic_store(&app.stop, FALSE);
  atomic_store(&app.lines, 0);
  atomic_store(&app.bytes, 0);
  if ((app.thread = g_thread_try_new("worker", worker, job, &error)) == NULL)
  {
    jobFree(job);
    message("The worker thread did not start", error->message);
    g_error_free(error);
    return FALSE;
  }
  app.job = job;
  gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(app.progress), 0);
  app.timer = g_timeout_add(PROGRESS_DELAY, onTimer, NULL);
  showStatus();
  showPlaceholders();
  updateCommands();
  return TRUE;
}

static void runAnalysis(void)
{
  job_t *job;

  if (app.thread != NULL || app.files.count == 0)
    return;
  if ((job = jobNew()) == NULL || !listCopy(&job->files, &app.files) ||
      !listCopy(&job->ignore, &app.ignore))
  {
    jobFree(job);
    noMemory();
    return;
  }
  job->options = app.options;
  startJob(job);
}

static void stopJob(void)
{
  if (app.thread == NULL)
    return;
  atomic_store(&app.stop, TRUE);
  showStatus();
  updateCommands();
}

/* find the lines in the files and with the options that made the results */
static void showLines(void)
{
  const row_t *row = currentRow();
  size_t len;
  job_t *job;

  if (row == NULL || app.thread != NULL)
    return;
  len = strlen(row->pattern);
  if ((job = jobNew()) == NULL || !listCopy(&job->files, &app.results->files) ||
      (job->match = malloc(len + 1)) == NULL)
  {
    jobFree(job);
    noMemory();
    return;
  }
  memcpy(job->match, row->pattern, len + 1);
  job->options = app.results->options;
  if (startJob(job))
  {
    setMatches(NULL);
    gtk_notebook_set_current_page(GTK_NOTEBOOK(app.tabs), 1);
  }
}

static void showJobErrors(const job_t *job)
{
  GString *buffer;
  size_t i;

  if (!job->out_of_memory && job->errors.count == 0)
    return;
  buffer = g_string_new(job->out_of_memory ? "There was not sufficient memory.\n" : NULL);
  for (i = 0; i < job->errors.count && i < SHOWN_ERRORS; i++)
  {
    if (buffer->len > 0)
      g_string_append_c(buffer, '\n');
    appendSafe(buffer, job->errors.items[i], CELL_BYTES);
  }
  if (job->errors.count > SHOWN_ERRORS)
  {
    g_string_append(buffer, "\n\nand ");
    appendNumber(buffer, job->errors.count - SHOWN_ERRORS);
    g_string_append(buffer, " more");
  }
  message("The result is possibly not complete", buffer->str);
  g_string_free(buffer, TRUE);
}

static gboolean jobDone(gpointer user)
{
  job_t *job = app.job;

  (void)user;
  g_thread_join(app.thread);
  app.thread = NULL;
  app.job = NULL;
  g_source_remove(app.timer);

  if (app.closing)
  {
    jobFree(job);
    gtk_window_destroy(app.window);
    return G_SOURCE_REMOVE;
  }

  if (job->match != NULL)
  {
    setMatches(job);
    showStatus();
    updateCommands();
  }
  else
  {
    /* the view has pointers to the old results */
    app.view.count = 0;
    app.current = NO_ROW;
    rowsReplace(app.rows, 0);
    jobFree(app.results);
    app.results = job;
    app.ignoreUsed = job->ignore.count;
    setMatches(NULL);
    gtk_notebook_set_current_page(GTK_NOTEBOOK(app.tabs), 0);
    if (!jobApplyIgnore(job, &app.ignore))
      noMemory();
    refreshView();
  }
  showJobErrors(job);
  return G_SOURCE_REMOVE;
}

/****
 *
 * files
 *
 ****/

/* The path of a file, or NULL with a text in problems. A pipe or a device could
   keep the worker thread for all time. The library examines the other files. */
static char *filePath(GFile *file, GString *problems)
{
  char *path = g_file_get_path(file), *uri;
  const char *problem = NULL;
  struct stat info;

  if (path == NULL)
    problem = "This file is not on this computer: ";
  else if (stat(path, &info) == 0 && !S_ISREG(info.st_mode))
    problem = S_ISDIR(info.st_mode) ? "This is a directory: " : "This is not a regular file: ";
  if (problem == NULL)
    return path;

  uri = path != NULL ? path : g_file_get_uri(file);
  if (problems->len > 0)
    g_string_append_c(problems, '\n');
  g_string_append(problems, problem);
  appendSafe(problems, uri, CELL_BYTES);
  g_free(uri);
  return NULL;
}

static void addFile(textList_t *files, GFile *file, GString *problems)
{
  char *path = filePath(file, problems);

  if (path != NULL && !listAdd(files, path, strlen(path)))
    noMemory();
  g_free(path);
}

/* takes the content of the list and the problems */
static void setFiles(textList_t *files, GString *problems, int add)
{
  if (files->count > 0 && app.thread == NULL)
  {
    if (!add)
      listFree(&app.files);
    if (!listCopy(&app.files, files))
      noMemory();
    showTitle();
    updateCommands();
    runAnalysis();
  }
  listFree(files);
  if (problems->len > 0)
    message("Some files were not opened", problems->str);
  g_string_free(problems, TRUE);
}

static GtkFileDialog *newFileDialog(const char *title, const char *type, const char *const *patterns)
{
  GtkFileDialog *dialog = gtk_file_dialog_new();
  GListStore *filters = g_list_store_new(GTK_TYPE_FILE_FILTER);
  GtkFileFilter *all = gtk_file_filter_new(), *some = gtk_file_filter_new();

  gtk_file_filter_set_name(all, "All files");
  gtk_file_filter_add_pattern(all, "*");
  gtk_file_filter_set_name(some, type);
  for (; *patterns != NULL; patterns++)
    gtk_file_filter_add_pattern(some, *patterns);
  /* the first one is active, and many logs have no extension */
  g_list_store_append(filters, all);
  g_list_store_append(filters, some);
  gtk_file_dialog_set_title(dialog, title);
  gtk_file_dialog_set_filters(dialog, G_LIST_MODEL(filters));
  g_object_unref(all);
  g_object_unref(some);
  g_object_unref(filters);

  app.dialogs++;
  app.fileDialog = TRUE;
  updateCommands();
  return dialog;
}

static void fileDialogDone(GError *error)
{
  app.fileDialog = FALSE;
  dialogClosed();
  if (error != NULL && !g_error_matches(error, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED) &&
      !g_error_matches(error, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_CANCELLED))
    message("The file dialog failed", error->message);
  g_clear_error(&error);
}

static void onLogsSelected(GObject *source, GAsyncResult *result, gpointer add)
{
  GError *error = NULL;
  GListModel *selected = gtk_file_dialog_open_multiple_finish(GTK_FILE_DIALOG(source), result, &error);
  GString *problems;
  textList_t files = { 0 };
  guint i;

  fileDialogDone(error);
  if (selected == NULL)
    return;
  problems = g_string_new(NULL);
  for (i = 0; i < g_list_model_get_n_items(selected); i++)
  {
    GFile *file = g_list_model_get_item(selected, i);

    addFile(&files, file, problems);
    g_object_unref(file);
  }
  g_object_unref(selected);
  setFiles(&files, problems, GPOINTER_TO_INT(add));
}

static void openLogs(int add)
{
  static const char *const patterns[] = { "*.log", "*.txt", "*.out", "*.csv", NULL };
  GtkFileDialog *dialog = newFileDialog(add ? "Add logs" : "Open logs", "Log files", patterns);

  gtk_file_dialog_open_multiple(dialog, app.window, NULL, onLogsSelected, GINT_TO_POINTER(add));
  g_object_unref(dialog);
}

static gboolean onDrop(GtkDropTarget *target, const GValue *value, double x, double y, gpointer user)
{
  GSList *dropped, *item;
  textList_t files = { 0 };
  GString *problems;

  (void)target;
  (void)x;
  (void)y;
  (void)user;
  if (app.thread != NULL || app.dialogs > 0)
    return FALSE;
  problems = g_string_new(NULL);
  dropped = gdk_file_list_get_files(g_value_get_boxed(value));
  for (item = dropped; item != NULL; item = item->next)
    addFile(&files, item->data, problems);
  g_slist_free(dropped);
  setFiles(&files, problems, FALSE);
  return TRUE;
}

/* Write a new file and then give it the correct name, so that a full disk does
   not destroy the old one. The writers return FALSE if they failed. Returns 0 or
   an errno value. */
static int replaceFile(const char *path, int (*writer)(FILE *out, int format), int format)
{
  char *temp = g_strdup_printf("%s.%08x.tmp", path, g_random_int());
  struct stat old;
  int fd, error = 0;
  FILE *out;

  if (stat(path, &old) != 0)
    old.st_mode = 0;
  else if (!S_ISREG(old.st_mode))
    error = EINVAL;
  if (error == 0 && (fd = open(temp, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666)) == -1)
    error = errno;
  if (error != 0)
  {
    g_free(temp);
    return error;
  }

  if ((out = fdopen(fd, "wb")) == NULL)
  {
    error = errno;
    close(fd);
  }
  else
  {
    /* the new file has the permissions of the old one */
    if (old.st_mode != 0 && fchmod(fd, old.st_mode & 0777) != 0)
      error = errno;
    errno = 0;
    if (error == 0 && (!writer(out, format) || fflush(out) != 0 || fsync(fd) != 0))
      error = errno != 0 ? errno : EIO;
    if (fclose(out) != 0 && error == 0)
      error = errno;
  }
  if (error == 0 && rename(temp, path) != 0)
    error = errno;
  if (error != 0)
    unlink(temp);
  g_free(temp);
  return error;
}

static int saveFile(const char *path, int (*writer)(FILE *out, int format), int format)
{
  /* if the name is a symlink, keep it and replace the file that it points to */
  char *real = realpath(path, NULL);
  int error = replaceFile(real != NULL ? real : path, writer, format);

  free(real);
  if (error != 0)
    fileError("The file was not saved", path, error);
  return error == 0;
}

static int writeIgnore(FILE *out, int format)
{
  (void)format;
  return listSave(&app.ignore, out);
}

static int writeExport(FILE *out, int format)
{
  return viewExport(&app.view, format, out);
}

/* the path that the user selected, or NULL */
static char *savePath(GObject *source, GAsyncResult *result)
{
  GError *error = NULL;
  GFile *file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), result, &error);
  char *path = NULL;

  fileDialogDone(error);
  if (file != NULL)
  {
    if ((path = g_file_get_path(file)) == NULL)
      message("The file was not saved", "Select a directory on this computer.");
    g_object_unref(file);
  }
  return path;
}

static void onExportSelected(GObject *source, GAsyncResult *result, gpointer format)
{
  char *path = savePath(source, result);

  if (path == NULL)
    return;
  /* the user can also type the extension */
  if (g_str_has_suffix(path, ".csv") || g_str_has_suffix(path, ".CSV"))
    format = GINT_TO_POINTER(EXPORT_CSV);
  saveFile(path, writeExport, GPOINTER_TO_INT(format));
  g_free(path);
}

static void exportView(const char *type)
{
  static const char *const patterns[] = { "*.txt", "*.csv", NULL };
  int format = strcmp(type, "csv") == 0 ? EXPORT_CSV :
               strcmp(type, "templates") == 0 ? EXPORT_TEMPLATES : EXPORT_TEXT;
  GtkFileDialog *dialog = newFileDialog("Export the templates shown", "Text and CSV", patterns);

  gtk_file_dialog_set_initial_name(dialog, format == EXPORT_CSV ? "templates.csv" : "templates.txt");
  gtk_file_dialog_save(dialog, app.window, NULL, onExportSelected, GINT_TO_POINTER(format));
  g_object_unref(dialog);
}

/****
 *
 * ignore list
 *
 ****/

static void setIgnorePath(const char *path)
{
  char *copy = g_strdup(path);

  g_free(app.ignorePath);
  app.ignorePath = copy;
}

/* continue with the step that waited for the ignore list */
static void doNext(int saved)
{
  void (*next)(void) = app.next;

  app.next = NULL;
  if (saved && next != NULL)
    next();
}

static void writeIgnoreFile(const char *path)
{
  int saved = saveFile(path, writeIgnore, 0);
  guint i;

  if (saved)
  {
    setIgnorePath(path);
    app.ignoreChanged = FALSE;
    /* the file is now different from the list before each step */
    for (i = 0; i < app.batches->len; i++)
      g_array_index(app.batches, batch_t, i).changed = TRUE;
    showStatus();
    updateCommands();
  }
  doNext(saved);
}

static void onIgnoreNameSelected(GObject *source, GAsyncResult *result, gpointer user)
{
  char *path = savePath(source, result);

  (void)user;
  if (path != NULL)
    writeIgnoreFile(path);
  else
    doNext(FALSE);
  g_free(path);
}

static const char *const listPatterns[] = { "*.txt", "*.tmpltr", NULL };

static void saveIgnore(int ask)
{
  GtkFileDialog *dialog;

  if (!ask && app.ignorePath != NULL)
  {
    writeIgnoreFile(app.ignorePath);
    return;
  }
  dialog = newFileDialog("Save ignore list", "Templates", listPatterns);
  if (app.ignorePath != NULL)
  {
    GFile *file = g_file_new_for_path(app.ignorePath);

    gtk_file_dialog_set_initial_file(dialog, file);
    g_object_unref(file);
  }
  else
    gtk_file_dialog_set_initial_name(dialog, "ignore.txt");
  gtk_file_dialog_save(dialog, app.window, NULL, onIgnoreNameSelected, NULL);
  g_object_unref(dialog);
}

static void onSaveResponse(AdwAlertDialog *dialog, const char *response)
{
  (void)dialog;
  if (strcmp(response, "save") == 0)
    saveIgnore(FALSE);
  else
    doNext(strcmp(response, "discard") == 0);
}

/* do the step, but first ask the user if it would lose the list */
static void afterIgnoreIsSafe(void (*next)(void))
{
  AdwAlertDialog *dialog;

  if (!app.ignoreChanged)
  {
    next();
    return;
  }
  app.next = next;
  dialog = ADW_ALERT_DIALOG(adw_alert_dialog_new("Save the ignore list?",
                                                 "The ignore list has changes that are not saved."));
  adw_alert_dialog_add_responses(dialog, "cancel", "_Cancel", "discard", "_Do not save", "save",
                                 "_Save", NULL);
  adw_alert_dialog_set_response_appearance(dialog, "discard", ADW_RESPONSE_DESTRUCTIVE);
  adw_alert_dialog_set_response_appearance(dialog, "save", ADW_RESPONSE_SUGGESTED);
  adw_alert_dialog_set_default_response(dialog, "save");
  adw_alert_dialog_set_close_response(dialog, "cancel");
  g_signal_connect(dialog, "response", G_CALLBACK(onSaveResponse), NULL);
  presentDialog(ADW_DIALOG(dialog));
}

static void ignoreListChanged(void)
{
  if (app.results != NULL && !jobApplyIgnore(app.results, &app.ignore))
    noMemory();
  refreshView();
}

static void onIgnoreSelected(GObject *source, GAsyncResult *result, gpointer user)
{
  GError *failed = NULL;
  GFile *file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), result, &failed);
  GString *problems;
  size_t before = app.ignore.count;
  char *path;
  FILE *in;
  int ok = FALSE, error;

  (void)user;
  fileDialogDone(failed);
  if (file == NULL)
    return;
  problems = g_string_new(NULL);
  path = filePath(file, problems);
  g_object_unref(file);
  if (path == NULL)
    message("The ignore list was not loaded", problems->str);
  g_string_free(problems, TRUE);
  if (path == NULL)
    return;

  if ((in = fopen(path, "rbe")) != NULL)
    ok = listLoad(&app.ignore, in);
  error = errno;
  if (in != NULL)
    fclose(in);
  if (!ok)
    fileError("The ignore list was not loaded", path, error);
  else
  {
    /* Save must not write the entries of two lists to one of the files */
    setIgnorePath(before == 0 ? path : NULL);
    if (before > 0)
      app.ignoreChanged = TRUE;
    /* undo is only for steps after the load */
    g_array_set_size(app.batches, 0);
    ignoreListChanged();
  }
  g_free(path);
}

static void loadIgnore(void)
{
  GtkFileDialog *dialog = newFileDialog("Load ignore list", "Templates", listPatterns);

  gtk_file_dialog_open(dialog, app.window, NULL, onIgnoreSelected, NULL);
  g_object_unref(dialog);
}

static void ignoreSelected(void)
{
  GtkBitset *selected = gtk_selection_model_get_selection(app.selection);
  batch_t batch = { app.ignore.count, app.ignoreChanged };
  int ok = TRUE, comments = FALSE, focus = hasFocus(app.list);
  guint first = gtk_bitset_get_minimum(selected), position;
  GtkBitsetIter iter;
  gboolean more;

  for (more = gtk_bitset_iter_init_first(&iter, selected, &position); ok && more;
       more = gtk_bitset_iter_next(&iter, &position))
  {
    const char *pattern;

    if (position >= app.view.count)
      break;
    pattern = app.view.rows[position]->pattern;
    if (pattern[0] == '#')
      comments = TRUE;
    else
      ok = listAdd(&app.ignore, pattern, strlen(pattern));
  }
  gtk_bitset_unref(selected);
  if (!ok)
  {
    listTruncate(&app.ignore, batch.count);
    noMemory();
  }
  if (app.ignore.count > batch.count)
  {
    g_array_append_val(app.batches, batch);
    app.ignoreChanged = TRUE;
    ignoreListChanged();
    /* go on with the next template */
    if (app.view.count > 0)
      selectRow(MIN(first, (guint)app.view.count - 1), focus);
  }
  if (comments)
    message("Not in the ignore list",
            "A template that starts with # cannot be in an ignore list, because # starts a comment.");
}

static void undoIgnore(void)
{
  batch_t batch = g_array_index(app.batches, batch_t, app.batches->len - 1);

  g_array_set_size(app.batches, app.batches->len - 1);
  listTruncate(&app.ignore, batch.count);
  app.ignoreChanged = batch.changed;
  ignoreListChanged();
  /* the list was possibly empty, and then it lost the focus */
  gtk_widget_grab_focus(app.list);
}

static void clearIgnore(void)
{
  if (app.thread != NULL)
    return;
  listFree(&app.ignore);
  g_array_set_size(app.batches, 0);
  setIgnorePath(NULL);
  app.ignoreChanged = FALSE;
  ignoreListChanged();
}

/****
 *
 * other commands
 *
 ****/

static void copySelected(GtkSelectionModel *selection)
{
  GtkBitset *selected = gtk_selection_model_get_selection(selection);
  GString *buffer = g_string_new(NULL);
  GtkBitsetIter iter;
  gboolean more;
  guint position;

  for (more = gtk_bitset_iter_init_first(&iter, selected, &position); more;
       more = gtk_bitset_iter_next(&iter, &position))
  {
    if (selection == app.lineSelection)
    {
      if (app.matches != NULL && position < app.matches->lines.count)
        appendSafe(buffer, app.matches->lines.items[position], 0);
    }
    else if (position < app.view.count)
    {
      const row_t *row = app.view.rows[position];

      g_string_append_printf(buffer, "%" PRIu64 "\t", row->count);
      appendSafe(buffer, rowTemplate(row), 0);
      g_string_append_c(buffer, '\t');
      appendSafe(buffer, row->sample, 0);
    }
    g_string_append_c(buffer, '\n');
  }
  gtk_bitset_unref(selected);
  gdk_clipboard_set_text(gtk_widget_get_clipboard(GTK_WIDGET(app.window)), buffer->str);
  g_string_free(buffer, TRUE);
}

static GtkWidget *settingsRow(AdwPreferencesGroup *group, const char *title, const char *subtitle,
                              double least, double most, double step, double value)
{
  GtkWidget *row = adw_spin_row_new_with_range(least, most, step);

  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);
  adw_action_row_set_subtitle(ADW_ACTION_ROW(row), subtitle);
  adw_spin_row_set_value(ADW_SPIN_ROW(row), value);
  adw_preferences_group_add(group, row);
  return row;
}

/* also takes a number that the user typed without Enter */
static double rowValue(GObject *dialog, const char *name)
{
  AdwSpinRow *row = g_object_get_data(dialog, name);

  adw_spin_row_update(row);
  return adw_spin_row_get_value(row);
}

static void onSettingsClosed(GObject *dialog)
{
  app.options.cluster_depth = (int)rowValue(dialog, "depth");
  app.options.max_templates = (uint64_t)rowValue(dialog, "templates");
  app.options.max_memory = (uint64_t)rowValue(dialog, "memory") * 1048576;
}

static void showSettings(void)
{
  AdwDialog *dialog = adw_preferences_dialog_new();
  AdwPreferencesPage *page = ADW_PREFERENCES_PAGE(adw_preferences_page_new());
  AdwPreferencesGroup *group = ADW_PREFERENCES_GROUP(adw_preferences_group_new());

  adw_dialog_set_title(dialog, "Settings");
  adw_preferences_group_set_description(group, "New settings apply at the next run.");
  g_object_set_data(G_OBJECT(dialog), "depth",
                    settingsRow(group, "Cluster depth", "Lines to examine for each template", 1,
                                TMPLTR_MAX_CLUSTER_DEPTH, 1, app.options.cluster_depth));
  g_object_set_data(G_OBJECT(dialog), "templates",
                    settingsRow(group, "Most templates", "0 is no limit", 0, INT_MAX, 10000,
                                (double)app.options.max_templates));
  g_object_set_data(G_OBJECT(dialog), "memory",
                    settingsRow(group, "Most memory for templates in MB", "0 is no limit", 0, INT_MAX,
                                256, (double)(app.options.max_memory / 1048576)));
  adw_preferences_page_add(page, group);
  adw_preferences_dialog_add(ADW_PREFERENCES_DIALOG(dialog), page);
  g_signal_connect(dialog, "closed", G_CALLBACK(onSettingsClosed), NULL);
  presentDialog(dialog);
}

static void showFields(void)
{
  static const char *const fields[][2] = {
    { "%s", "text" }, { "%c", "one character" }, { "%d", "integer" },
    { "%f", "number with a decimal point" }, { "%x", "hexadecimal number" },
    { "%i", "IPv4 address" }, { "%I", "IPv6 address" }, { "%m", "MAC address" },
    { "%D", "syslog date and time" }, { "%t", "ISO date and time" }, { "%b", "BASE64 data" }
  };
  AdwAlertDialog *dialog = newMessage("Field types",
    "A template shows the type of each field. If Cluster is on, a field that has the same value in "
    "all of its examined lines shows that value. The cluster depth sets how many lines are examined.");
  GtkWidget *grid = gtk_grid_new();
  size_t i;

  gtk_grid_set_column_spacing(GTK_GRID(grid), 24);
  gtk_grid_set_row_spacing(GTK_GRID(grid), 6);
  gtk_widget_set_halign(grid, GTK_ALIGN_CENTER);
  for (i = 0; i < G_N_ELEMENTS(fields); i++)
  {
    GtkWidget *type = gtk_label_new(fields[i][0]), *text = gtk_label_new(fields[i][1]);

    gtk_widget_add_css_class(type, "monospace");
    gtk_widget_set_halign(text, GTK_ALIGN_START);
    gtk_grid_attach(GTK_GRID(grid), type, 0, (int)i, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), text, 1, (int)i, 1, 1);
  }
  adw_alert_dialog_set_extra_child(dialog, grid);
  presentDialog(ADW_DIALOG(dialog));
}

static void showAbout(void)
{
  AdwDialog *dialog = adw_about_dialog_new();

  g_object_set(dialog, "application-name", APP_NAME, "application-icon", APP_ID,
               "version", tmpltr_version(), "developer-name", "Ron Dilley",
               "copyright", "Copyright (c) 2008-2026, Ron Dilley",
               "license-type", GTK_LICENSE_GPL_3_0, "website", WEB_SITE, NULL);
  presentDialog(dialog);
}

static void focusFilter(void)
{
  gtk_widget_grab_focus(app.filter);
  gtk_editable_select_region(GTK_EDITABLE(app.filter), 0, -1);
}

/* Esc: stop the work, or else remove the filter */
static void escape(void)
{
  if (app.thread != NULL)
    stopJob();
  else
    gtk_editable_set_text(GTK_EDITABLE(app.filter), "");
}

/* GTK does not call this for an action that updateCommands() disabled */
static void onAction(GSimpleAction *action, GVariant *parameter, gpointer user)
{
  const char *name = g_action_get_name(G_ACTION(action));

  (void)user;
  if (strcmp(name, "open") == 0 || strcmp(name, "add") == 0)
    openLogs(strcmp(name, "add") == 0);
  else if (strcmp(name, "load-ignore") == 0)
    loadIgnore();
  else if (strcmp(name, "save-ignore") == 0)
    saveIgnore(FALSE);
  else if (strcmp(name, "save-ignore-as") == 0)
    saveIgnore(TRUE);
  else if (strcmp(name, "clear-ignore") == 0)
    afterIgnoreIsSafe(clearIgnore);
  else if (strcmp(name, "export") == 0)
    exportView(g_variant_get_string(parameter, NULL));
  else if (strcmp(name, "run") == 0)
    runAnalysis();
  else if (strcmp(name, "stop") == 0)
    stopJob();
  else if (strcmp(name, "settings") == 0)
    showSettings();
  else if (strcmp(name, "ignore") == 0)
    ignoreSelected();
  else if (strcmp(name, "undo-ignore") == 0)
    undoIgnore();
  else if (strcmp(name, "show-lines") == 0)
    showLines();
  else if (strcmp(name, "copy") == 0)
    copySelected(app.selection);
  else if (strcmp(name, "copy-lines") == 0)
    copySelected(app.lineSelection);
  else if (strcmp(name, "find") == 0)
    focusFilter();
  else if (strcmp(name, "fields") == 0)
    showFields();
  else if (strcmp(name, "about") == 0)
    showAbout();
  else if (strcmp(name, "close") == 0)
    gtk_window_close(app.window);
}

static void onOption(GSimpleAction *action, GVariant *value, gpointer option)
{
  g_simple_action_set_state(action, value);
  *(int *)option = g_variant_get_boolean(value);
  runAnalysis();
}

/****
 *
 * lists
 *
 ****/

static void setupCell(GtkSignalListItemFactory *factory, GtkListItem *item, gpointer column)
{
  GtkWidget *label = gtk_label_new(NULL);

  (void)factory;
  gtk_label_set_xalign(GTK_LABEL(label), GPOINTER_TO_INT(column) == SORT_COUNT ? 1 : 0);
  gtk_label_set_single_line_mode(GTK_LABEL(label), TRUE);
  if (GPOINTER_TO_INT(column) != COLUMNS)
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
  gtk_widget_add_css_class(label, "monospace");
  g_object_set_data(G_OBJECT(label), "item", item);
  gtk_list_item_set_child(item, label);
}

/* column COLUMNS is the list of matching lines */
static void bindCell(GtkSignalListItemFactory *factory, GtkListItem *item, gpointer column)
{
  GtkLabel *label = GTK_LABEL(gtk_list_item_get_child(item));
  guint position = gtk_list_item_get_position(item);
  const char *text = "";
  char *copy;

  (void)factory;
  if (GPOINTER_TO_INT(column) == COLUMNS)
  {
    if (app.matches != NULL && position < app.matches->lines.count)
      text = app.matches->lines.items[position];
  }
  else if (position < app.view.count)
  {
    const row_t *row = app.view.rows[position];

    if (GPOINTER_TO_INT(column) == SORT_COUNT)
    {
      GString *count = g_string_new(NULL);

      appendNumber(count, row->count);
      gtk_label_set_text(label, count->str);
      g_string_free(count, TRUE);
      return;
    }
    text = GPOINTER_TO_INT(column) == SORT_TEMPLATE ? rowTemplate(row) : row->sample;
  }
  copy = safe(text, CELL_BYTES);
  g_strdelimit(copy, "\t", ' ');
  gtk_label_set_text(label, copy);
  free(copy);
}

static GtkListItemFactory *newFactory(int column)
{
  GtkListItemFactory *factory = gtk_signal_list_item_factory_new();

  g_signal_connect(factory, "setup", G_CALLBACK(setupCell), GINT_TO_POINTER(column));
  g_signal_connect(factory, "bind", G_CALLBACK(bindCell), GINT_TO_POINTER(column));
  return factory;
}

/* GTK shows the arrow, and viewUpdate() sorts */
static void onSortChanged(GtkSorter *sorter)
{
  GtkColumnViewColumn *column =
    gtk_column_view_sorter_get_primary_sort_column(GTK_COLUMN_VIEW_SORTER(sorter));
  int i;

  for (i = 0; i < COLUMNS; i++)
    if (app.columns[i] == column)
    {
      app.sortColumn = i;
      app.descending = gtk_column_view_sorter_get_primary_sort_order(GTK_COLUMN_VIEW_SORTER(sorter)) ==
                       GTK_SORT_DESCENDING;
      refreshView();
    }
}

static void addColumn(int index, const char *title, int width)
{
  GtkColumnViewColumn *column = gtk_column_view_column_new(title, newFactory(index));
  GtkSorter *sorter = GTK_SORTER(gtk_custom_sorter_new(NULL, NULL, NULL));

  /* the header is a button only if there is a sorter */
  gtk_column_view_column_set_sorter(column, sorter);
  g_object_unref(sorter);
  gtk_column_view_column_set_resizable(column, TRUE);
  if (width > 0)
    gtk_column_view_column_set_fixed_width(column, width);
  else
    gtk_column_view_column_set_expand(column, TRUE);
  gtk_column_view_append_column(GTK_COLUMN_VIEW(app.list), column);
  app.columns[index] = column;
  g_object_unref(column);
}

static void onActivate(GtkWidget *list, guint position)
{
  (void)list;
  app.current = position;
  showDetails();
  if (app.dialogs == 0)
    showLines();
}

static void popupMenu(double x, double y)
{
  GdkRectangle point = { (int)x, (int)y, 1, 1 };

  if (!hasSelection(app.selection))
    return;
  gtk_popover_set_pointing_to(GTK_POPOVER(app.menu), &point);
  gtk_popover_popup(GTK_POPOVER(app.menu));
}

/* a click on a row that is not selected selects only this row */
static void onRightClick(GtkGestureClick *gesture, int count, double x, double y)
{
  GtkWidget *widget = gtk_widget_pick(app.list, x, y, GTK_PICK_DEFAULT), *child;

  (void)count;
  gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_CLAIMED);
  for (; widget != NULL && widget != app.list; widget = gtk_widget_get_parent(widget))
    for (child = widget; child != NULL; child = gtk_widget_get_first_child(child))
    {
      GtkListItem *item = g_object_get_data(G_OBJECT(child), "item");

      if (item == NULL)
        continue;
      if (!gtk_list_item_get_selected(item))
        gtk_selection_model_select_item(app.selection, gtk_list_item_get_position(item), TRUE);
      popupMenu(x, y);
      return;
    }
}

static gboolean onMenuKey(GtkWidget *widget, GVariant *args, gpointer user)
{
  (void)widget;
  (void)args;
  (void)user;
  popupMenu(40, 40);
  return TRUE;
}

/****
 *
 * main window
 *
 ****/

static gboolean onEscape(GtkWidget *widget, GVariant *args, gpointer user)
{
  (void)widget;
  (void)args;
  (void)user;
  escape();
  return TRUE;
}

/* a text field has its own undo */
static gboolean onUndoKey(GtkWidget *widget, GVariant *args, gpointer user)
{
  (void)widget;
  (void)args;
  (void)user;
  if (hasFocus(app.filter))
    return FALSE;
  return gtk_widget_activate_action(GTK_WIDGET(app.window), "win.undo-ignore", NULL);
}

static void addKey(GtkWidget *widget, const char *key, GtkShortcutAction *action)
{
  GtkEventController *controller = gtk_shortcut_controller_new();

  gtk_shortcut_controller_add_shortcut(GTK_SHORTCUT_CONTROLLER(controller),
                                       gtk_shortcut_new(gtk_shortcut_trigger_parse_string(key), action));
  gtk_widget_add_controller(widget, controller);
}

/* actions without a menu entry in the window have a key here */
static void addActions(void)
{
  static const GActionEntry actions[] = {
    { .name = "open", .activate = onAction }, { .name = "add", .activate = onAction },
    { .name = "load-ignore", .activate = onAction }, { .name = "save-ignore", .activate = onAction },
    { .name = "save-ignore-as", .activate = onAction }, { .name = "clear-ignore", .activate = onAction },
    { .name = "export", .activate = onAction, .parameter_type = "s" },
    { .name = "run", .activate = onAction }, { .name = "stop", .activate = onAction },
    { .name = "settings", .activate = onAction }, { .name = "ignore", .activate = onAction },
    { .name = "undo-ignore", .activate = onAction }, { .name = "show-lines", .activate = onAction },
    { .name = "copy", .activate = onAction }, { .name = "copy-lines", .activate = onAction },
    { .name = "find", .activate = onAction }, { .name = "fields", .activate = onAction },
    { .name = "about", .activate = onAction }, { .name = "close", .activate = onAction }
  };
  static const GActionEntry cluster = { .name = "cluster", .state = "false", .change_state = onOption };
  static const GActionEntry greedy = { .name = "greedy", .state = "false", .change_state = onOption };
  static const char *const keys[][2] = {
    { "win.open", "<Control>o" }, { "win.add", "<Control><Shift>o" },
    { "win.load-ignore", "<Control>l" }, { "win.save-ignore", "<Control>s" },
    { "win.save-ignore-as", "<Control><Shift>s" }, { "win.export::text", "<Control>e" },
    { "win.find", "<Control>f" }, { "win.run", "F5" }, { "win.fields", "F1" },
    { "win.close", "<Control>q" }
  };
  GActionMap *map = G_ACTION_MAP(app.window);
  size_t i;

  g_action_map_add_action_entries(map, actions, G_N_ELEMENTS(actions), NULL);
  g_action_map_add_action_entries(map, &cluster, 1, &app.options.cluster);
  g_action_map_add_action_entries(map, &greedy, 1, &app.options.greedy);
  for (i = 0; i < G_N_ELEMENTS(keys); i++)
  {
    const char *accels[] = { keys[i][1], NULL };

    gtk_application_set_accels_for_action(GTK_APPLICATION(app.application), keys[i][0], accels);
  }
}

/* key is only text, addKey() makes it work */
static void addMenuItem(GMenu *menu, const char *label, const char *action, const char *key)
{
  GMenuItem *item = g_menu_item_new(label, action);

  if (key != NULL)
    g_menu_item_set_attribute(item, "accel", "s", key);
  g_menu_append_item(menu, item);
  g_object_unref(item);
}

static void addSection(GMenu *menu, GMenu *section)
{
  g_menu_append_section(menu, NULL, G_MENU_MODEL(section));
  g_object_unref(section);
}

static GMenuModel *mainMenu(void)
{
  GMenu *menu = g_menu_new(), *section = g_menu_new(), *types = g_menu_new();

  addMenuItem(section, "_Add logs...", "win.add", NULL);
  g_menu_append(types, "_Text, same as the tmpltr command", "win.export::text");
  g_menu_append(types, "Te_mplates only, for -t and -M", "win.export::templates");
  g_menu_append(types, "_CSV", "win.export::csv");
  g_menu_append_submenu(section, "_Export the templates shown", G_MENU_MODEL(types));
  g_object_unref(types);
  addSection(menu, section);

  section = g_menu_new();
  addMenuItem(section, "_Load ignore list...", "win.load-ignore", NULL);
  addMenuItem(section, "_Save ignore list", "win.save-ignore", NULL);
  addMenuItem(section, "Save ignore list _as...", "win.save-ignore-as", NULL);
  addMenuItem(section, "_Undo ignore", "win.undo-ignore", "<Control>z");
  addMenuItem(section, "_Clear ignore list", "win.clear-ignore", NULL);
  addSection(menu, section);

  section = g_menu_new();
  addMenuItem(section, "S_ettings", "win.settings", NULL);
  addMenuItem(section, "_Field types", "win.fields", NULL);
  addMenuItem(section, "A_bout tmpltr", "win.about", NULL);
  addSection(menu, section);
  return G_MENU_MODEL(menu);
}

static GMenuModel *listMenu(void)
{
  GMenu *menu = g_menu_new(), *section = g_menu_new();

  addMenuItem(section, "Show _matching lines", "win.show-lines", "Return");
  addMenuItem(section, "_Copy", "win.copy", "<Control>c");
  addSection(menu, section);
  section = g_menu_new();
  addMenuItem(section, "_Ignore", "win.ignore", "Delete");
  addMenuItem(section, "_Undo ignore", "win.undo-ignore", "<Control>z");
  addSection(menu, section);
  return G_MENU_MODEL(menu);
}

static GtkWidget *scrolled(GtkWidget *child)
{
  GtkWidget *window = gtk_scrolled_window_new();

  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(window), child);
  gtk_widget_set_vexpand(window, TRUE);
  return window;
}

static GtkWidget *newHeader(void)
{
  GtkWidget *header = adw_header_bar_new(), *button;
  GMenuModel *menu = mainMenu();

  app.title = adw_window_title_new(APP_NAME, NULL);
  adw_header_bar_set_title_widget(ADW_HEADER_BAR(header), app.title);

  button = gtk_button_new_with_mnemonic("_Open logs...");
  gtk_actionable_set_action_name(GTK_ACTIONABLE(button), "win.open");
  adw_header_bar_pack_start(ADW_HEADER_BAR(header), button);
  app.run = gtk_button_new_with_mnemonic("_Run");
  adw_header_bar_pack_start(ADW_HEADER_BAR(header), app.run);

  button = gtk_menu_button_new();
  gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(button), "open-menu-symbolic");
  gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(button), menu);
  gtk_menu_button_set_primary(GTK_MENU_BUTTON(button), TRUE);
  gtk_widget_set_tooltip_text(button, "Main menu");
  g_object_unref(menu);
  adw_header_bar_pack_end(ADW_HEADER_BAR(header), button);
  return header;
}

static GtkWidget *newToolbar(void)
{
  GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12), *button;

  gtk_widget_add_css_class(bar, "toolbar");
  button = gtk_check_button_new_with_mnemonic("_Cluster");
  gtk_widget_set_tooltip_text(button, "Show the fields that do not change");
  gtk_actionable_set_action_name(GTK_ACTIONABLE(button), "win.cluster");
  gtk_box_append(GTK_BOX(bar), button);
  button = gtk_check_button_new_with_mnemonic("_Greedy");
  gtk_widget_set_tooltip_text(button, "Ignore quotes");
  gtk_actionable_set_action_name(GTK_ACTIONABLE(button), "win.greedy");
  gtk_box_append(GTK_BOX(bar), button);

  app.filter = gtk_search_entry_new();
  gtk_search_entry_set_search_delay(GTK_SEARCH_ENTRY(app.filter), FILTER_DELAY);
  gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(app.filter),
                                        "Text in the template or in the first line");
  gtk_accessible_update_property(GTK_ACCESSIBLE(app.filter), GTK_ACCESSIBLE_PROPERTY_LABEL, "Filter", -1);
  gtk_widget_set_hexpand(app.filter, TRUE);
  g_signal_connect(app.filter, "search-changed", G_CALLBACK(refreshView), NULL);
  g_signal_connect(app.filter, "stop-search", G_CALLBACK(escape), NULL);
  gtk_box_append(GTK_BOX(bar), app.filter);
  return bar;
}

static GtkWidget *newList(void)
{
  GtkGesture *click = gtk_gesture_click_new();
  GMenuModel *menu = listMenu();
  GtkSorter *sorter;

  app.rows = g_object_new(ROWS_TYPE, NULL);
  app.selection = GTK_SELECTION_MODEL(gtk_multi_selection_new(G_LIST_MODEL(app.rows)));
  g_signal_connect(app.selection, "selection-changed", G_CALLBACK(onSelectionChanged), NULL);
  app.list = gtk_column_view_new(g_object_ref(app.selection));
  gtk_widget_add_css_class(app.list, "data-table");
  gtk_accessible_update_property(GTK_ACCESSIBLE(app.list), GTK_ACCESSIBLE_PROPERTY_LABEL, "Templates", -1);
  addColumn(SORT_COUNT, "Lines", 110);
  addColumn(SORT_TEMPLATE, "Template", 560);
  addColumn(SORT_SAMPLE, "First line", 0);
  gtk_column_view_sort_by_column(GTK_COLUMN_VIEW(app.list), app.columns[SORT_COUNT], GTK_SORT_ASCENDING);
  g_signal_connect(app.list, "activate", G_CALLBACK(onActivate), NULL);
  sorter = gtk_column_view_get_sorter(GTK_COLUMN_VIEW(app.list));
  g_signal_connect(sorter, "changed", G_CALLBACK(onSortChanged), NULL);

  app.menu = gtk_popover_menu_new_from_model(menu);
  g_object_unref(menu);
  gtk_popover_set_has_arrow(GTK_POPOVER(app.menu), FALSE);
  gtk_widget_set_halign(app.menu, GTK_ALIGN_START);
  gtk_widget_set_parent(app.menu, app.list);
  g_signal_connect_swapped(app.list, "destroy", G_CALLBACK(gtk_widget_unparent), app.menu);
  gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), GDK_BUTTON_SECONDARY);
  g_signal_connect(click, "pressed", G_CALLBACK(onRightClick), NULL);
  gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(click), GTK_PHASE_CAPTURE);
  gtk_widget_add_controller(app.list, GTK_EVENT_CONTROLLER(click));

  addKey(app.list, "Delete", gtk_named_action_new("win.ignore"));
  addKey(app.list, "<Control>c", gtk_named_action_new("win.copy"));
  addKey(app.list, "Menu|<Shift>F10", gtk_callback_action_new(onMenuKey, NULL, NULL));

  app.placeholder = adw_status_page_new();
  adw_status_page_set_icon_name(ADW_STATUS_PAGE(app.placeholder), "text-x-generic-symbolic");
  gtk_widget_add_css_class(app.placeholder, "compact");
  app.listStack = gtk_stack_new();
  gtk_stack_add_named(GTK_STACK(app.listStack), app.placeholder, "empty");
  gtk_stack_add_named(GTK_STACK(app.listStack), scrolled(app.list), "list");
  return app.listStack;
}

static GtkWidget *newTabs(void)
{
  GtkListItemFactory *factory = newFactory(COLUMNS);
  GtkWidget *view = gtk_text_view_new();
  GtkWidget *empty = gtk_label_new("Select a template and press Enter to find its lines.");

  gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
  gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(view), FALSE);
  gtk_text_view_set_accepts_tab(GTK_TEXT_VIEW(view), FALSE);
  gtk_text_view_set_monospace(GTK_TEXT_VIEW(view), TRUE);
  gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view), GTK_WRAP_WORD_CHAR);
  gtk_text_view_set_left_margin(GTK_TEXT_VIEW(view), 12);
  gtk_text_view_set_right_margin(GTK_TEXT_VIEW(view), 12);
  gtk_text_view_set_top_margin(GTK_TEXT_VIEW(view), 8);
  gtk_text_view_set_bottom_margin(GTK_TEXT_VIEW(view), 8);
  gtk_accessible_update_property(GTK_ACCESSIBLE(view), GTK_ACCESSIBLE_PROPERTY_LABEL, "Details", -1);
  app.details = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
  gtk_text_buffer_create_tag(app.details, "title", "weight", PANGO_WEIGHT_BOLD, NULL);

  app.lineRows = g_object_new(ROWS_TYPE, NULL);
  app.lineSelection = GTK_SELECTION_MODEL(gtk_multi_selection_new(G_LIST_MODEL(app.lineRows)));
  g_signal_connect(app.lineSelection, "selection-changed", G_CALLBACK(updateCommands), NULL);
  app.lineList = gtk_list_view_new(g_object_ref(app.lineSelection), factory);
  gtk_accessible_update_property(GTK_ACCESSIBLE(app.lineList), GTK_ACCESSIBLE_PROPERTY_LABEL,
                                 "Matching lines", -1);
  addKey(app.lineList, "<Control>c", gtk_named_action_new("win.copy-lines"));

  gtk_widget_add_css_class(empty, "dim-label");
  app.linesStack = gtk_stack_new();
  gtk_stack_add_named(GTK_STACK(app.linesStack), empty, "empty");
  gtk_stack_add_named(GTK_STACK(app.linesStack), scrolled(app.lineList), "list");

  app.tabs = gtk_notebook_new();
  gtk_notebook_append_page(GTK_NOTEBOOK(app.tabs), scrolled(view), gtk_label_new("Details"));
  app.linesTitle = gtk_label_new("Matching lines");
  gtk_notebook_append_page(GTK_NOTEBOOK(app.tabs), app.linesStack, app.linesTitle);
  return app.tabs;
}

static GtkWidget *newStatusBar(void)
{
  GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);

  gtk_widget_add_css_class(bar, "toolbar");
  app.status = gtk_label_new(NULL);
  gtk_label_set_ellipsize(GTK_LABEL(app.status), PANGO_ELLIPSIZE_END);
  gtk_label_set_xalign(GTK_LABEL(app.status), 0);
  gtk_widget_set_hexpand(app.status, TRUE);
  gtk_widget_add_css_class(app.status, "numeric");
  gtk_box_append(GTK_BOX(bar), app.status);
  app.progress = gtk_progress_bar_new();
  gtk_widget_set_valign(app.progress, GTK_ALIGN_CENTER);
  gtk_box_append(GTK_BOX(bar), app.progress);
  return bar;
}

static void closeWindow(void)
{
  if (app.thread != NULL)
  {
    /* jobDone() closes the window */
    app.closing = TRUE;
    stopJob();
  }
  else
    gtk_window_destroy(app.window);
}

static gboolean onCloseRequest(void)
{
  /* a file dialog or the question about the ignore list is open */
  if (!app.closing && !app.fileDialog && app.next == NULL)
    afterIgnoreIsSafe(closeWindow);
  return TRUE;
}

static void createWindow(void)
{
  GtkWidget *view = adw_toolbar_view_new(), *paned = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
  GtkDropTarget *drop = gtk_drop_target_new(GDK_TYPE_FILE_LIST, GDK_ACTION_COPY);

  app.window = GTK_WINDOW(adw_application_window_new(GTK_APPLICATION(app.application)));
  gtk_window_set_default_size(app.window, 1200, 760);
  gtk_window_set_icon_name(app.window, APP_ID);
  gtk_widget_set_size_request(GTK_WIDGET(app.window), 640, 400);
  addActions();

  adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(view), newHeader());
  adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(view), newToolbar());
  adw_toolbar_view_add_bottom_bar(ADW_TOOLBAR_VIEW(view), newStatusBar());
  adw_toolbar_view_set_top_bar_style(ADW_TOOLBAR_VIEW(view), ADW_TOOLBAR_RAISED);
  adw_toolbar_view_set_bottom_bar_style(ADW_TOOLBAR_VIEW(view), ADW_TOOLBAR_RAISED);
  gtk_paned_set_start_child(GTK_PANED(paned), newList());
  gtk_paned_set_end_child(GTK_PANED(paned), newTabs());
  gtk_paned_set_shrink_start_child(GTK_PANED(paned), FALSE);
  gtk_paned_set_shrink_end_child(GTK_PANED(paned), FALSE);
  gtk_paned_set_position(GTK_PANED(paned), 400);
  adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(view), paned);
  adw_application_window_set_content(ADW_APPLICATION_WINDOW(app.window), view);

  /* before the text fields, which take the names of the files as text */
  gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(drop), GTK_PHASE_CAPTURE);
  g_signal_connect(drop, "drop", G_CALLBACK(onDrop), NULL);
  gtk_widget_add_controller(GTK_WIDGET(app.window), GTK_EVENT_CONTROLLER(drop));
  addKey(GTK_WIDGET(app.window), "Escape", gtk_callback_action_new(onEscape, NULL, NULL));
  addKey(GTK_WIDGET(app.window), "<Control>z", gtk_callback_action_new(onUndoKey, NULL, NULL));
  g_signal_connect(app.window, "close-request", G_CALLBACK(onCloseRequest), NULL);

  showTitle();
  showStatus();
  showPlaceholders();
  updateCommands();
  gtk_window_present(app.window);
}

/****
 *
 * main function
 *
 ****/

static void onStart(void)
{
  if (app.window == NULL)
    createWindow();
}

/* files on the command line, or from the file manager */
static void onOpen(GApplication *application, GFile **opened, int count)
{
  GString *problems = g_string_new(NULL);
  textList_t files = { 0 };
  int i;

  (void)application;
  onStart();
  for (i = 0; i < count; i++)
    addFile(&files, opened[i], problems);
  setFiles(&files, problems, FALSE);
}

int main(int argc, char *argv[])
{
  int ret;

  app.current = NO_ROW;
  app.batches = g_array_new(FALSE, FALSE, sizeof(batch_t));
  optionsInit(&app.options);
  /* each start makes its own window, with its own ignore list */
  app.application = adw_application_new(APP_ID, G_APPLICATION_HANDLES_OPEN | G_APPLICATION_NON_UNIQUE);
  g_signal_connect(app.application, "activate", G_CALLBACK(onStart), NULL);
  g_signal_connect(app.application, "open", G_CALLBACK(onOpen), NULL);
  ret = g_application_run(G_APPLICATION(app.application), argc, argv);

  if (app.thread != NULL)
  {
    atomic_store(&app.stop, TRUE);
    g_thread_join(app.thread);
    jobFree(app.job);
  }
  g_object_unref(app.application);
  g_clear_object(&app.selection);
  g_clear_object(&app.lineSelection);
  viewFree(&app.view);
  jobFree(app.results);
  jobFree(app.matches);
  listFree(&app.files);
  listFree(&app.ignore);
  g_array_free(app.batches, TRUE);
  g_free(app.ignorePath);
  return ret;
}
