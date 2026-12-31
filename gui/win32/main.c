/*****
 *
 * Description: Graphical program for Windows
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
 * thread talks to the window only with atomic numbers and one posted message,
 * so it never waits for the window.
 *
 ****/

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <cderr.h>
#include <commctrl.h>
#include <commdlg.h>
#include <objbase.h>
#include <process.h>
#include <shellapi.h>
#include <uxtheme.h>

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "../../include/libtmpltr.h"
#include "../core/model.h"
#include "resource.h"

/****
 *
 * defines
 *
 ****/

#define APP_NAME L"tmpltr"
#define CLASS_NAME L"tmpltrMain"

#define WM_JOB_DONE (WM_APP + 1) /* lParam is the job */

#define TIMER_PROGRESS 1
#define TIMER_FILTER 2
#define FILTER_DELAY 200

/* most bytes of one text in a list or in the details */
#define CELL_BYTES 1024
#define DETAIL_BYTES 65536

/* names of all files from one dialog */
#define NAMES_SIZE 65536

#define SHOWN_ERRORS 8

#define COLUMNS 3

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
  HINSTANCE instance;
  HWND window, open, run, cluster, greedy, filterLabel, filter, list, tabs, details, lineList;
  HWND status, progress;
  HFONT font, fixedFont;
  UINT dpi;

  int split;        /* height of the template list in 1/1000 */
  int dragging;
  int sortColumn, descending;

  options_t options;
  textList_t files;
  textList_t ignore;
  batch_t *batches;
  size_t batchCount, batchSize;
  size_t ignoreUsed; /* entries that the library used for the results */
  int ignoreChanged; /* the list is not saved */
  wchar_t ignorePath[MAX_PATH * 4];

  job_t *results;   /* templates */
  job_t *matches;   /* lines of one template */
  view_t view;

  HANDLE thread;    /* NULL if there is no work */
  int matching;     /* the work is to find lines */
  int closing;
  uint64_t totalBytes;
  volatile LONG stop;
  volatile LONG64 lines, bytes;
} app;

/****
 *
 * text
 *
 ****/

/* the functions that return text return NULL without memory, use free() */
static wchar_t *toWide(const char *text)
{
  int size = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
  wchar_t *wide = size > 0 ? malloc((size_t)size * sizeof(wchar_t)) : NULL;

  if (wide != NULL)
    MultiByteToWideChar(CP_UTF8, 0, text, -1, wide, size);
  return wide;
}

static char *toUtf8(const wchar_t *wide)
{
  int size = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
  char *text = size > 0 ? malloc((size_t)size) : NULL;

  if (text != NULL)
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, text, size, NULL, NULL);
  return text;
}

/* for log data, see safeText() */
static wchar_t *safeWide(const char *text, size_t max)
{
  char *safe = safeText(text, max);
  wchar_t *wide = safe != NULL ? toWide(safe) : NULL;

  free(safe);
  return wide;
}

/* text that grows */
typedef struct {
  wchar_t *text;
  size_t len, size;
  int failed;
} buffer_t;

static void append(buffer_t *buffer, const wchar_t *text)
{
  size_t len = text != NULL ? wcslen(text) : 0;

  if (text == NULL)
    buffer->failed = TRUE;
  if (buffer->failed)
    return;
  if (buffer->len + len + 1 > buffer->size)
  {
    size_t size = 2 * (buffer->len + len + 1);
    wchar_t *more = realloc(buffer->text, size * sizeof(wchar_t));

    if (more == NULL)
    {
      buffer->failed = TRUE;
      return;
    }
    buffer->text = more;
    buffer->size = size;
  }
  memcpy(buffer->text + buffer->len, text, (len + 1) * sizeof(wchar_t));
  buffer->len += len;
}

static void appendSafe(buffer_t *buffer, const char *text, size_t max)
{
  wchar_t *wide = safeWide(text, max);

  append(buffer, wide);
  free(wide);
}

/* a number with the separators that the user selected in Windows */
static const wchar_t *number(uint64_t value, wchar_t *buf, int size)
{
  wchar_t digits[32], thousand[8] = L",", decimal[8] = L".";
  NUMBERFMTW format = { 0, 0, 3, decimal, thousand, 1 };

  swprintf(digits, ARRAYSIZE(digits), L"%llu", (unsigned long long)value);
  GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_STHOUSAND, thousand, ARRAYSIZE(thousand));
  if (GetNumberFormatEx(LOCALE_NAME_USER_DEFAULT, 0, digits, &format, buf, size) == 0)
    swprintf(buf, (size_t)size, L"%ls", digits);
  return buf;
}

static void appendNumber(buffer_t *buffer, uint64_t value)
{
  wchar_t buf[48];

  append(buffer, number(value, buf, ARRAYSIZE(buf)));
}

static const wchar_t *fileName(const wchar_t *path)
{
  const wchar_t *name = wcsrchr(path, L'\\');

  return name != NULL ? name + 1 : path;
}

/****
 *
 * messages
 *
 ****/

static int message(const wchar_t *text, UINT type)
{
  return MessageBoxW(app.window, text, APP_NAME, type);
}

static void noMemory(void)
{
  message(L"There is not sufficient memory for this operation.", MB_ICONERROR);
}

static void showBuffer(buffer_t *buffer, UINT type)
{
  if (buffer->failed)
    noMemory();
  else if (buffer->text != NULL)
    message(buffer->text, type);
  free(buffer->text);
}

static void fileError(const wchar_t *what, const wchar_t *path, int error)
{
  buffer_t buffer = { 0 };
  wchar_t reason[256];

  if (_wcserror_s(reason, ARRAYSIZE(reason), error) != 0)
    reason[0] = L'\0';
  append(&buffer, what);
  append(&buffer, L"\n\n");
  append(&buffer, path);
  append(&buffer, L"\n");
  append(&buffer, reason);
  showBuffer(&buffer, MB_ICONERROR);
}

/****
 *
 * window state
 *
 ****/

static int scale(int size)
{
  return MulDiv(size, (int)app.dpi, 96);
}

static void showTitle(void)
{
  buffer_t buffer = { 0 };

  if (app.files.count > 0)
  {
    wchar_t *path = toWide(app.files.items[0]);

    append(&buffer, path != NULL ? fileName(path) : NULL);
    free(path);
    if (app.files.count > 1)
    {
      append(&buffer, L" and ");
      appendNumber(&buffer, app.files.count - 1);
      append(&buffer, L" more");
    }
    append(&buffer, L" - ");
  }
  append(&buffer, APP_NAME);
  if (!buffer.failed)
    SetWindowTextW(app.window, buffer.text);
  free(buffer.text);
}

static void showStatus(void)
{
  buffer_t buffer = { 0 };

  if (app.thread != NULL)
  {
    append(&buffer, app.stop ? L"Stopping" : app.matching ? L"Finding lines" : L"Analyzing");
    append(&buffer, L": ");
    appendNumber(&buffer, (uint64_t)InterlockedCompareExchange64(&app.lines, 0, 0));
    append(&buffer, L" lines");
  }
  else if (app.results != NULL)
  {
    size_t i, ignored = 0;

    for (i = 0; i < app.results->row_count; i++)
      ignored += app.results->rows[i].ignored != 0;
    if (app.results->cancelled)
      append(&buffer, L"STOPPED, not complete  |  ");
    if (app.results->dropped > 0)
    {
      append(&buffer, L"LIMIT: ");
      appendNumber(&buffer, app.results->dropped);
      append(&buffer, L" lines are not in the list  |  ");
    }
    appendNumber(&buffer, app.results->line_count);
    append(&buffer, L" lines  |  ");
    appendNumber(&buffer, app.results->row_count);
    append(&buffer, L" templates  |  ");
    appendNumber(&buffer, app.view.count);
    append(&buffer, L" shown  |  ");
    appendNumber(&buffer, ignored);
    append(&buffer, L" ignored now  |  ");
    appendNumber(&buffer, app.ignore.count);
    append(&buffer, app.ignoreChanged ? L" in ignore list (not saved)" : L" in ignore list");
    /* the library did not collect these templates */
    if (app.ignore.count < app.ignoreUsed)
      append(&buffer, L"  |  Ignore list changed, press F5");
  }
  else
  {
    append(&buffer, L"Ready");
    if (app.ignore.count > 0)
    {
      append(&buffer, L"  |  ");
      appendNumber(&buffer, app.ignore.count);
      append(&buffer, L" in ignore list");
    }
  }
  if (!buffer.failed)
    SendMessageW(app.status, SB_SETTEXTW, 0, (LPARAM)buffer.text);
  free(buffer.text);
}

static void enableCommand(UINT command, int enabled)
{
  EnableMenuItem(GetMenu(app.window), command, MF_BYCOMMAND | (enabled ? MF_ENABLED : MF_GRAYED));
}

static void updateCommands(void)
{
  HMENU menu = GetMenu(app.window);
  int idle = app.thread == NULL;
  int selected = ListView_GetSelectedCount(app.list) > 0;

  enableCommand(IDM_OPEN, idle);
  enableCommand(IDM_ADD, idle);
  enableCommand(IDM_RUN, idle && app.files.count > 0);
  enableCommand(IDM_STOP, !idle);
  enableCommand(IDM_CLUSTER, idle);
  enableCommand(IDM_GREEDY, idle);
  enableCommand(IDM_SETTINGS, idle);
  enableCommand(IDM_LOAD_IGNORE, idle);
  enableCommand(IDM_SAVE_IGNORE, app.ignore.count > 0 || app.ignoreChanged);
  enableCommand(IDM_SAVE_IGNORE_AS, app.ignore.count > 0 || app.ignoreChanged);
  enableCommand(IDM_EXPORT, idle && app.view.count > 0);
  enableCommand(IDM_IGNORE, idle && selected);
  enableCommand(IDM_UNDO_IGNORE, idle && app.batchCount > 0);
  enableCommand(IDM_CLEAR_IGNORE, idle && app.ignore.count > 0);
  enableCommand(IDM_SHOW_LINES, idle && selected);
  CheckMenuItem(menu, IDM_CLUSTER, app.options.cluster ? MF_CHECKED : MF_UNCHECKED);
  CheckMenuItem(menu, IDM_GREEDY, app.options.greedy ? MF_CHECKED : MF_UNCHECKED);

  DragAcceptFiles(app.window, idle);
  EnableWindow(app.open, idle);
  EnableWindow(app.cluster, idle);
  EnableWindow(app.greedy, idle);
  Button_SetCheck(app.cluster, app.options.cluster);
  Button_SetCheck(app.greedy, app.options.greedy);
  SetWindowTextW(app.run, idle ? L"&Run" : L"&Stop");
  EnableWindow(app.run, idle ? app.files.count > 0 : !app.stop);
  ShowWindow(app.progress, idle ? SW_HIDE : SW_SHOW);
}

static row_t *focusedRow(void)
{
  int item = ListView_GetNextItem(app.list, -1, LVNI_FOCUSED);

  if (item < 0 || (size_t)item >= app.view.count ||
      !(ListView_GetItemState(app.list, item, LVIS_SELECTED) & LVIS_SELECTED))
    item = ListView_GetNextItem(app.list, -1, LVNI_SELECTED);
  return item >= 0 && (size_t)item < app.view.count ? app.view.rows[item] : NULL;
}

static void showDetails(void)
{
  const row_t *row = focusedRow();
  buffer_t buffer = { 0 };

  if (row != NULL)
  {
    append(&buffer, L"Lines:       ");
    appendNumber(&buffer, row->count);
    if (row->clustered != NULL)
    {
      append(&buffer, L"\r\n\r\nClustered:   ");
      appendSafe(&buffer, row->clustered, DETAIL_BYTES);
    }
    append(&buffer, L"\r\n\r\nTemplate:    ");
    appendSafe(&buffer, row->pattern, DETAIL_BYTES);
    append(&buffer, L"\r\n\r\nFirst line:  ");
    appendSafe(&buffer, row->sample, DETAIL_BYTES);
    if (strlen(rowTemplate(row)) > DETAIL_BYTES || strlen(row->pattern) > DETAIL_BYTES)
      append(&buffer, L"\r\n\r\nThis template is too long to show in full. Export it to see all of it.");
  }
  if (!buffer.failed)
    SetWindowTextW(app.details, buffer.text != NULL ? buffer.text : L"");
  free(buffer.text);
}

static void showTab(void)
{
  int tab = TabCtrl_GetCurSel(app.tabs);

  ShowWindow(app.details, tab == 0 ? SW_SHOW : SW_HIDE);
  ShowWindow(app.lineList, tab == 1 ? SW_SHOW : SW_HIDE);
}

static void selectItem(int item)
{
  ListView_SetItemState(app.list, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
  if (item >= 0)
  {
    ListView_SetItemState(app.list, item, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    ListView_EnsureVisible(app.list, item, FALSE);
  }
}

/* make the list again after a change of the results, the filter or the order */
static void refreshView(void)
{
  const row_t *row = focusedRow();
  wchar_t wide[512];
  char *filter;
  size_t i;
  int item = -1;

  GetWindowTextW(app.filter, wide, ARRAYSIZE(wide));
  if ((filter = toUtf8(wide)) == NULL ||
      !viewUpdate(&app.view, app.results, filter, app.sortColumn, app.descending))
    noMemory();
  free(filter);

  for (i = 0; row != NULL && i < app.view.count; i++)
    if (app.view.rows[i] == row)
      item = (int)i;
  ListView_SetItemCountEx(app.list, (int)app.view.count, 0);
  selectItem(item);
  InvalidateRect(app.list, NULL, TRUE);
  showDetails();
  showStatus();
  updateCommands();
}

static void showSortArrow(void)
{
  HWND header = ListView_GetHeader(app.list);
  int i;

  for (i = 0; i < COLUMNS; i++)
  {
    HDITEMW item = { 0 };

    item.mask = HDI_FORMAT;
    Header_GetItem(header, i, &item);
    item.fmt &= ~(HDF_SORTUP | HDF_SORTDOWN);
    if (i == app.sortColumn)
      item.fmt |= app.descending ? HDF_SORTDOWN : HDF_SORTUP;
    Header_SetItem(header, i, &item);
  }
}

static void setMatches(job_t *job)
{
  buffer_t title = { 0 };
  TCITEMW item = { 0 };

  jobFree(app.matches);
  app.matches = job;
  append(&title, L"Matching lines");
  if (job != NULL)
  {
    append(&title, L" (");
    if (job->matches > job->lines.count)
    {
      append(&title, L"first ");
      appendNumber(&title, job->lines.count);
      append(&title, L" of ");
    }
    appendNumber(&title, job->matches);
    append(&title, job->cancelled ? L", stopped)" : L")");
  }
  if (!title.failed)
  {
    item.mask = TCIF_TEXT;
    item.pszText = title.text;
    TabCtrl_SetItem(app.tabs, 1, &item);
  }
  free(title.text);
  ListView_SetItemState(app.lineList, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
  ListView_SetItemCountEx(app.lineList, job != NULL ? (int)job->lines.count : 0, 0);
  InvalidateRect(app.lineList, NULL, TRUE);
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
  InterlockedExchange64(&app.lines, (LONG64)lines);
  InterlockedExchange64(&app.bytes, (LONG64)bytes);
  return InterlockedCompareExchange(&app.stop, 0, 0) != 0;
}

static unsigned __stdcall worker(void *arg)
{
  jobRun(arg);
  PostMessageW(app.window, WM_JOB_DONE, 0, (LPARAM)arg);
  return 0;
}

static uint64_t filesSize(const textList_t *files)
{
  uint64_t total = 0;
  size_t i;

  for (i = 0; i < files->count; i++)
  {
    WIN32_FILE_ATTRIBUTE_DATA data;
    wchar_t *path = toWide(files->items[i]);

    if (path != NULL && GetFileAttributesExW(path, GetFileExInfoStandard, &data))
      total += ((uint64_t)data.nFileSizeHigh << 32) | data.nFileSizeLow;
    free(path);
  }
  return total;
}

/* the job belongs to the thread, or is free if this function returns FALSE */
static int startJob(job_t *job)
{
  job->progress = onProgress;
  app.matching = job->match != NULL;
  app.totalBytes = filesSize(&job->files);
  app.stop = FALSE;
  app.lines = app.bytes = 0;
  if ((app.thread = (HANDLE)_beginthreadex(NULL, 0, worker, job, 0, NULL)) == NULL)
  {
    jobFree(job);
    message(L"Windows did not start the worker thread.", MB_ICONERROR);
    return FALSE;
  }
  SendMessageW(app.progress, PBM_SETPOS, 0, 0);
  SetTimer(app.window, TIMER_PROGRESS, 100, NULL);
  showStatus();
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
  InterlockedExchange(&app.stop, TRUE);
  showStatus();
  updateCommands();
}

/* find the lines in the files and with the options that made the results */
static void showLines(void)
{
  const row_t *row = focusedRow();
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
    TabCtrl_SetCurSel(app.tabs, 1);
    showTab();
  }
}

static void showJobErrors(const job_t *job)
{
  buffer_t buffer = { 0 };
  size_t i;

  if (job->out_of_memory)
    append(&buffer, L"There was not sufficient memory. The result is not complete.\n\n");
  if (job->errors.count > 0)
    append(&buffer, L"There were problems, and the result is possibly not complete:\n");
  for (i = 0; i < job->errors.count && i < SHOWN_ERRORS; i++)
  {
    append(&buffer, L"\n");
    appendSafe(&buffer, job->errors.items[i], CELL_BYTES);
  }
  if (job->errors.count > SHOWN_ERRORS)
  {
    append(&buffer, L"\n\nand ");
    appendNumber(&buffer, job->errors.count - SHOWN_ERRORS);
    append(&buffer, L" more");
  }
  showBuffer(&buffer, MB_ICONWARNING);
}

static void jobDone(job_t *job)
{
  WaitForSingleObject(app.thread, INFINITE);
  CloseHandle(app.thread);
  app.thread = NULL;
  KillTimer(app.window, TIMER_PROGRESS);

  if (app.closing)
  {
    jobFree(job);
    DestroyWindow(app.window);
    return;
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
    ListView_SetItemCountEx(app.list, 0, 0);
    jobFree(app.results);
    app.results = job;
    app.ignoreUsed = job->ignore.count;
    setMatches(NULL);
    TabCtrl_SetCurSel(app.tabs, 0);
    showTab();
    if (!jobApplyIgnore(job, &app.ignore))
      noMemory();
    refreshView();
  }
  showJobErrors(job);
}

/****
 *
 * files
 *
 ****/

/* Add a path to a list, returns FALSE without memory. The list has full paths,
   because the file dialogs can change the current directory. */
static int addPath(textList_t *list, const wchar_t *path)
{
  DWORD size = GetFullPathNameW(path, 0, NULL, NULL);
  wchar_t *full = size > 0 ? malloc(size * sizeof(wchar_t)) : NULL;
  char *text = NULL;
  int ret;

  if (full != NULL && GetFullPathNameW(path, size, full, NULL) < size)
    text = toUtf8(full);
  ret = text != NULL && listAdd(list, text, strlen(text));
  free(full);
  free(text);
  return ret;
}

/* takes the content of the list */
static void setFiles(textList_t *files, int add)
{
  if (files->count > 0)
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
}

static void openLogs(int add)
{
  OPENFILENAMEW dialog = { sizeof(dialog) };
  textList_t files = { 0 };
  wchar_t *names;
  int ok = TRUE;

  if (app.thread != NULL)
    return;
  if ((names = calloc(NAMES_SIZE, sizeof(wchar_t))) == NULL)
  {
    noMemory();
    return;
  }
  dialog.hwndOwner = app.window;
  dialog.lpstrFilter = L"All files\0*.*\0Log files\0*.log;*.txt;*.out;*.csv\0";
  dialog.lpstrFile = names;
  dialog.nMaxFile = NAMES_SIZE;
  dialog.lpstrTitle = add ? L"Add logs" : L"Open logs";
  dialog.Flags = OFN_EXPLORER | OFN_ALLOWMULTISELECT | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY |
                 OFN_NOCHANGEDIR;
  if (GetOpenFileNameW(&dialog))
  {
    const wchar_t *name = names + wcslen(names) + 1;

    if (*name == L'\0')
      ok = addPath(&files, names);
    /* more than one file: the directory, and then each name */
    for (; ok && *name != L'\0'; name += wcslen(name) + 1)
    {
      buffer_t path = { 0 };

      append(&path, names);
      if (names[wcslen(names) - 1] != L'\\')
        append(&path, L"\\");
      append(&path, name);
      ok = !path.failed && addPath(&files, path.text);
      free(path.text);
    }
  }
  else if (CommDlgExtendedError() == FNERR_BUFFERTOOSMALL)
    message(L"You selected too many files. Select fewer files, and add the others in a second step.",
            MB_ICONERROR);
  free(names);
  if (!ok)
  {
    noMemory();
    listFree(&files);
  }
  setFiles(&files, add);
}

static void dropFiles(HDROP drop)
{
  UINT count = DragQueryFileW(drop, 0xffffffff, NULL, 0), i;
  textList_t files = { 0 };
  int ok = TRUE;

  for (i = 0; ok && i < count; i++)
  {
    UINT len = DragQueryFileW(drop, i, NULL, 0);
    wchar_t *path = malloc((len + 1) * sizeof(wchar_t));

    ok = path != NULL && DragQueryFileW(drop, i, path, len + 1) > 0 && addPath(&files, path);
    free(path);
  }
  DragFinish(drop);
  if (!ok)
  {
    noMemory();
    listFree(&files);
  }
  if (app.thread == NULL)
    setFiles(&files, FALSE);
  listFree(&files);
}

/* Write a new file and then give it the correct name, so that a full disk does
   not destroy the old one. The writers return FALSE if they failed. */
static int saveFile(const wchar_t *path, int (*writer)(FILE *out, int format), int format)
{
  buffer_t temp = { 0 };
  wchar_t suffix[32];
  FILE *out;
  int ok, error;

  swprintf(suffix, ARRAYSIZE(suffix), L".%lu.tmp", GetCurrentProcessId());
  append(&temp, path);
  append(&temp, suffix);
  if (temp.failed)
  {
    noMemory();
    free(temp.text);
    return FALSE;
  }

  errno = 0;
  if ((out = _wfopen(temp.text, L"wb")) == NULL)
  {
    fileError(L"The file was not saved.", path, errno);
    free(temp.text);
    return FALSE;
  }
  ok = writer(out, format);
  error = errno;
  if (fclose(out) != 0 && ok)
  {
    error = errno;
    ok = FALSE;
  }
  if (ok && !MoveFileExW(temp.text, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
  {
    error = EACCES;
    ok = FALSE;
  }
  if (!ok)
  {
    DeleteFileW(temp.text);
    fileError(L"The file was not saved.", path, error);
  }
  free(temp.text);
  return ok;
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

/* returns the number of the selected file type, 0 if the user stopped */
static DWORD askSaveName(wchar_t *path, DWORD size, const wchar_t *title, const wchar_t *types,
                         const wchar_t *extension)
{
  OPENFILENAMEW dialog = { sizeof(dialog) };

  dialog.hwndOwner = app.window;
  dialog.lpstrFilter = types;
  dialog.nFilterIndex = 1;
  dialog.lpstrFile = path;
  dialog.nMaxFile = size;
  dialog.lpstrTitle = title;
  dialog.lpstrDefExt = extension;
  dialog.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST;
  return GetSaveFileNameW(&dialog) ? dialog.nFilterIndex : 0;
}

static void exportView(void)
{
  wchar_t path[ARRAYSIZE(app.ignorePath)] = L"";
  const wchar_t *extension;
  DWORD type;

  if (app.thread != NULL || app.view.count == 0)
    return;
  type = askSaveName(path, ARRAYSIZE(path), L"Export the templates shown",
                     L"Text, same as the tmpltr command (*.txt)\0*.txt\0"
                     L"Templates only, for -t and -M (*.txt)\0*.txt\0"
                     L"CSV (*.csv)\0*.csv\0", L"txt");
  if (type == 0)
    return;
  /* the user can also type the extension */
  extension = wcsrchr(path, L'.');
  if (extension != NULL && _wcsicmp(extension, L".csv") == 0)
    type = 3;
  saveFile(path, writeExport, type == 3 ? EXPORT_CSV : type == 2 ? EXPORT_TEMPLATES : EXPORT_TEXT);
}

/****
 *
 * ignore list
 *
 ****/

static int saveIgnore(int ask)
{
  wchar_t path[ARRAYSIZE(app.ignorePath)];
  size_t i;

  wcscpy(path, app.ignorePath);
  if ((ask || path[0] == L'\0') &&
      askSaveName(path, ARRAYSIZE(path), L"Save ignore list",
                  L"Templates (*.txt)\0*.txt\0All files\0*.*\0", L"txt") == 0)
    return FALSE;
  if (!saveFile(path, writeIgnore, 0))
    return FALSE;
  wcscpy(app.ignorePath, path);
  app.ignoreChanged = FALSE;
  /* the file is now different from the list before each step */
  for (i = 0; i < app.batchCount; i++)
    app.batches[i].changed = TRUE;
  showStatus();
  updateCommands();
  return TRUE;
}

/* returns FALSE if the user does not want to lose the list */
static int ignoreIsSafe(void)
{
  if (!app.ignoreChanged)
    return TRUE;
  switch (message(L"The ignore list has changes that are not saved. Save them now?",
                  MB_ICONWARNING | MB_YESNOCANCEL))
  {
  case IDYES:
    return saveIgnore(FALSE);
  case IDNO:
    return TRUE;
  default:
    return FALSE;
  }
}

/* keep the state of the list for undo */
static int startBatch(void)
{
  if (app.batchCount == app.batchSize)
  {
    size_t size = app.batchSize ? 2 * app.batchSize : 16;
    batch_t *batches = realloc(app.batches, size * sizeof(batch_t));

    if (batches == NULL)
    {
      noMemory();
      return FALSE;
    }
    app.batches = batches;
    app.batchSize = size;
  }
  app.batches[app.batchCount].count = app.ignore.count;
  app.batches[app.batchCount].changed = app.ignoreChanged;
  app.batchCount++;
  return TRUE;
}

static void ignoreListChanged(void)
{
  if (app.results != NULL && !jobApplyIgnore(app.results, &app.ignore))
    noMemory();
  refreshView();
}

static void loadIgnore(void)
{
  OPENFILENAMEW dialog = { sizeof(dialog) };
  wchar_t path[ARRAYSIZE(app.ignorePath)] = L"";
  size_t before = app.ignore.count;
  FILE *in;
  int ok, error;

  if (app.thread != NULL)
    return;
  dialog.hwndOwner = app.window;
  dialog.lpstrFilter = L"Templates (*.txt)\0*.txt\0All files\0*.*\0";
  dialog.lpstrFile = path;
  dialog.nMaxFile = ARRAYSIZE(path);
  dialog.lpstrTitle = L"Load ignore list";
  dialog.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
  if (!GetOpenFileNameW(&dialog))
    return;

  if ((in = _wfopen(path, L"rb")) == NULL)
  {
    fileError(L"The ignore list was not loaded.", path, errno);
    return;
  }
  ok = listLoad(&app.ignore, in);
  error = errno;
  fclose(in);
  if (!ok)
  {
    fileError(L"The ignore list was not loaded.", path, error);
    return;
  }

  /* Save must not write the entries of two lists to one of the files */
  if (before == 0)
    wcscpy(app.ignorePath, path);
  else
  {
    app.ignorePath[0] = L'\0';
    app.ignoreChanged = TRUE;
  }
  /* undo is only for steps after the load */
  app.batchCount = 0;
  ignoreListChanged();
}

static void ignoreSelected(void)
{
  size_t before = app.ignore.count, comments = 0;
  int item = -1, first = -1;
  int ok = TRUE;

  if (app.thread != NULL || ListView_GetSelectedCount(app.list) == 0 || !startBatch())
    return;
  while (ok && (item = ListView_GetNextItem(app.list, item, LVNI_SELECTED)) >= 0)
  {
    const row_t *row = app.view.rows[item];

    if (first < 0)
      first = item;
    if (row->pattern[0] == '#')
      comments++;
    else
      ok = listAdd(&app.ignore, row->pattern, strlen(row->pattern));
  }
  if (!ok)
  {
    listTruncate(&app.ignore, before);
    noMemory();
  }
  if (app.ignore.count > before)
  {
    app.ignoreChanged = TRUE;
    ignoreListChanged();
    /* go on with the next template */
    if (app.view.count > 0)
      selectItem(first < (int)app.view.count ? first : (int)app.view.count - 1);
  }
  else
    app.batchCount--;
  if (comments > 0)
    message(L"A template that starts with # cannot be in an ignore list, because # starts a comment.",
            MB_ICONINFORMATION);
}

static void undoIgnore(void)
{
  if (app.thread != NULL || app.batchCount == 0)
    return;
  app.batchCount--;
  listTruncate(&app.ignore, app.batches[app.batchCount].count);
  app.ignoreChanged = app.batches[app.batchCount].changed;
  ignoreListChanged();
}

static void clearIgnore(void)
{
  if (app.thread != NULL || app.ignore.count == 0 || !ignoreIsSafe())
    return;
  listFree(&app.ignore);
  app.batchCount = 0;
  app.ignorePath[0] = L'\0';
  app.ignoreChanged = FALSE;
  ignoreListChanged();
}

/****
 *
 * other commands
 *
 ****/

static void copyText(const wchar_t *text, size_t len)
{
  HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, (len + 1) * sizeof(wchar_t));
  void *data = memory != NULL ? GlobalLock(memory) : NULL;

  if (data == NULL)
  {
    if (memory != NULL)
      GlobalFree(memory);
    noMemory();
    return;
  }
  memcpy(data, text, (len + 1) * sizeof(wchar_t));
  GlobalUnlock(memory);
  if (!OpenClipboard(app.window))
  {
    GlobalFree(memory);
    message(L"A different program uses the clipboard. Try again.", MB_ICONERROR);
    return;
  }
  EmptyClipboard();
  /* after this, the memory belongs to Windows */
  if (SetClipboardData(CF_UNICODETEXT, memory) == NULL)
    GlobalFree(memory);
  CloseClipboard();
}

static void copySelected(void)
{
  int fromLines = GetFocus() == app.lineList;
  HWND list = fromLines ? app.lineList : app.list;
  buffer_t buffer = { 0 };
  int item = -1;

  while (!buffer.failed && (item = ListView_GetNextItem(list, item, LVNI_SELECTED)) >= 0)
  {
    if (fromLines)
      appendSafe(&buffer, app.matches->lines.items[item], 0);
    else
    {
      const row_t *row = app.view.rows[item];
      wchar_t count[32];

      swprintf(count, ARRAYSIZE(count), L"%llu\t", (unsigned long long)row->count);
      append(&buffer, count);
      appendSafe(&buffer, rowTemplate(row), 0);
      append(&buffer, L"\t");
      appendSafe(&buffer, row->sample, 0);
    }
    append(&buffer, L"\r\n");
  }
  if (buffer.failed)
    noMemory();
  else if (buffer.text != NULL)
    copyText(buffer.text, buffer.len);
  free(buffer.text);
}

static int readNumber(HWND dialog, int control, UINT least, UINT most, const wchar_t *problem, UINT *value)
{
  BOOL ok;

  *value = GetDlgItemInt(dialog, control, &ok, FALSE);
  if (ok && *value >= least && *value <= most)
    return TRUE;
  MessageBoxW(dialog, problem, APP_NAME, MB_ICONWARNING);
  SetFocus(GetDlgItem(dialog, control));
  Edit_SetSel(GetDlgItem(dialog, control), 0, -1);
  return FALSE;
}

static INT_PTR CALLBACK settingsProc(HWND dialog, UINT msg, WPARAM wParam, LPARAM lParam)
{
  UINT depth, templates, memory;

  (void)lParam;
  switch (msg)
  {
  case WM_INITDIALOG:
    SetDlgItemInt(dialog, IDC_DEPTH, (UINT)app.options.cluster_depth, FALSE);
    SetDlgItemInt(dialog, IDC_MAX_TEMPLATES, (UINT)app.options.max_templates, FALSE);
    SetDlgItemInt(dialog, IDC_MAX_MEMORY, (UINT)(app.options.max_memory / 1048576), FALSE);
    return TRUE;

  case WM_COMMAND:
    if (LOWORD(wParam) == IDCANCEL)
      EndDialog(dialog, IDCANCEL);
    else if (LOWORD(wParam) == IDOK &&
             readNumber(dialog, IDC_DEPTH, 1, TMPLTR_MAX_CLUSTER_DEPTH,
                        L"The cluster depth must be a number from 1 to 10000.", &depth) &&
             readNumber(dialog, IDC_MAX_TEMPLATES, 0, INT_MAX,
                        L"The number of templates must be from 0 to 2147483647.", &templates) &&
             readNumber(dialog, IDC_MAX_MEMORY, 0, INT_MAX,
                        L"The memory in MB must be a number from 0 to 2147483647.", &memory))
    {
      app.options.cluster_depth = (int)depth;
      app.options.max_templates = templates;
      app.options.max_memory = (uint64_t)memory * 1048576;
      EndDialog(dialog, IDOK);
    }
    return TRUE;
  }
  return FALSE;
}

static void showFields(void)
{
  message(L"A template shows the type of each field:\n\n"
          L"%s\ttext\n"
          L"%c\tone character\n"
          L"%d\tinteger\n"
          L"%f\tnumber with a decimal point\n"
          L"%x\thexadecimal number\n"
          L"%i\tIPv4 address\n"
          L"%I\tIPv6 address\n"
          L"%m\tMAC address\n"
          L"%D\tsyslog date and time\n"
          L"%t\tISO date and time\n"
          L"%b\tBASE64 data\n\n"
          L"If Cluster is on, a field that has the same value in all of its examined lines shows "
          L"that value. The cluster depth sets how many lines are examined.", MB_OK);
}

static void showAbout(void)
{
  buffer_t buffer = { 0 };

  append(&buffer, L"tmpltr ");
  appendSafe(&buffer, tmpltr_version(), 0);
  append(&buffer, L"\n\nCopyright (c) 2008-2026, Ron Dilley\n\n"
                  L"This program is free software with the GNU General Public License, version 3 or "
                  L"later. There is no warranty.");
  showBuffer(&buffer, MB_ICONINFORMATION);
}

static void onCommand(UINT command, UINT code)
{
  switch (command)
  {
  case IDM_OPEN:
  case IDM_ADD:
    openLogs(command == IDM_ADD);
    break;
  case IDM_LOAD_IGNORE:
    loadIgnore();
    break;
  case IDM_SAVE_IGNORE:
  case IDM_SAVE_IGNORE_AS:
    if (app.ignore.count > 0 || app.ignoreChanged)
      saveIgnore(command == IDM_SAVE_IGNORE_AS);
    break;
  case IDM_EXPORT:
    exportView();
    break;
  case IDM_EXIT:
    SendMessageW(app.window, WM_CLOSE, 0, 0);
    break;
  case IDM_RUN:
    /* the button has this number too, and it is Stop if there is work */
    if (app.thread != NULL && code == BN_CLICKED)
      stopJob();
    else
      runAnalysis();
    break;
  case IDM_STOP:
    stopJob();
    break;
  case IDCANCEL:
    /* Esc: stop the work, or else remove the filter */
    if (app.thread != NULL)
      stopJob();
    else
      SetWindowTextW(app.filter, L"");
    break;
  case IDM_CLUSTER:
  case IDM_GREEDY:
    if (app.thread != NULL)
      break;
    if (command == IDM_CLUSTER)
      app.options.cluster = !app.options.cluster;
    else
      app.options.greedy = !app.options.greedy;
    updateCommands();
    runAnalysis();
    break;
  case IDM_SETTINGS:
    if (app.thread == NULL)
      DialogBoxParamW(app.instance, MAKEINTRESOURCEW(IDD_SETTINGS), app.window, settingsProc, 0);
    break;
  case IDM_IGNORE:
    ignoreSelected();
    break;
  case IDM_UNDO_IGNORE:
    undoIgnore();
    break;
  case IDM_CLEAR_IGNORE:
    clearIgnore();
    break;
  case IDM_SHOW_LINES:
    showLines();
    break;
  case IDM_COPY:
    copySelected();
    break;
  case IDM_SELECT_ALL:
    ListView_SetItemState(GetFocus() == app.lineList ? app.lineList : app.list, -1, LVIS_SELECTED,
                          LVIS_SELECTED);
    break;
  case IDM_FIND:
    SetFocus(app.filter);
    Edit_SetSel(app.filter, 0, -1);
    break;
  case IDC_FILTER:
    /* wait until the user stops, the filter reads all of the text */
    if (code == EN_CHANGE)
      SetTimer(app.window, TIMER_FILTER, FILTER_DELAY, NULL);
    break;
  case IDM_FIELDS:
    showFields();
    break;
  case IDM_ABOUT:
    showAbout();
    break;
  }
}

/****
 *
 * layout
 *
 ****/

static void setFonts(void)
{
  NONCLIENTMETRICSW metrics = { sizeof(metrics) };
  LOGFONTW fixed = { 0 };
  HWND child;
  HFONT oldFont = app.font, oldFixed = app.fixedFont;

  SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, app.dpi);
  app.font = CreateFontIndirectW(&metrics.lfMessageFont);
  fixed.lfHeight = metrics.lfMessageFont.lfHeight;
  fixed.lfWeight = FW_NORMAL;
  fixed.lfCharSet = DEFAULT_CHARSET;
  fixed.lfQuality = CLEARTYPE_QUALITY;
  fixed.lfPitchAndFamily = FIXED_PITCH | FF_MODERN;
  wcscpy(fixed.lfFaceName, L"Consolas");
  app.fixedFont = CreateFontIndirectW(&fixed);

  for (child = GetWindow(app.window, GW_CHILD); child != NULL; child = GetWindow(child, GW_HWNDNEXT))
    SetWindowFont(child, child == app.list || child == app.lineList || child == app.details ?
                  app.fixedFont : app.font, TRUE);
  SetWindowFont(ListView_GetHeader(app.list), app.font, TRUE);
  SendMessageW(app.status, SB_SETMINHEIGHT, (WPARAM)scale(20), 0);
  if (oldFont != NULL)
    DeleteObject(oldFont);
  if (oldFixed != NULL)
    DeleteObject(oldFixed);
}

/* the space between the two halves, the user can move it */
static void splitterRect(RECT *rect)
{
  RECT status;
  int top = scale(44), bottom;

  GetClientRect(app.window, rect);
  GetWindowRect(app.status, &status);
  bottom = rect->bottom - (status.bottom - status.top);
  rect->top = top + MulDiv(bottom - top, app.split, 1000);
  rect->bottom = rect->top + scale(6);
}

static void layout(void)
{
  RECT client, splitter, status, page;
  int gap = scale(8), height = scale(28), x, top = scale(44), bottom, parts[2];

  GetClientRect(app.window, &client);
  if (client.right == 0)
    return;
  SendMessageW(app.status, WM_SIZE, 0, 0);
  GetWindowRect(app.status, &status);
  bottom = client.bottom - (status.bottom - status.top);
  parts[0] = client.right - scale(220);
  parts[1] = -1;
  SendMessageW(app.status, SB_SETPARTS, 2, (LPARAM)parts);
  SendMessageW(app.status, SB_GETRECT, 1, (LPARAM)&status);
  MoveWindow(app.progress, status.left + scale(4), status.top + scale(3),
             status.right - status.left - scale(24), status.bottom - status.top - scale(6), TRUE);

  x = gap;
  MoveWindow(app.open, x, gap, scale(110), height, TRUE);
  x += scale(110) + gap;
  MoveWindow(app.run, x, gap, scale(80), height, TRUE);
  x += scale(80) + 2 * gap;
  MoveWindow(app.cluster, x, gap, scale(80), height, TRUE);
  x += scale(80) + gap;
  MoveWindow(app.greedy, x, gap, scale(80), height, TRUE);
  x += scale(80) + gap;
  MoveWindow(app.filterLabel, x, gap, scale(44), height, TRUE);
  x += scale(44);
  MoveWindow(app.filter, x, gap + scale(2), max(client.right - x - gap, scale(60)), height - scale(4), TRUE);

  splitterRect(&splitter);
  MoveWindow(app.list, 0, top, client.right, splitter.top - top, TRUE);
  MoveWindow(app.tabs, 0, splitter.bottom, client.right, bottom - splitter.bottom, TRUE);
  SetRect(&page, 0, splitter.bottom, client.right, bottom);
  TabCtrl_AdjustRect(app.tabs, FALSE, &page);
  MoveWindow(app.details, page.left, page.top, page.right - page.left, page.bottom - page.top, TRUE);
  MoveWindow(app.lineList, page.left, page.top, page.right - page.left, page.bottom - page.top, TRUE);
}

static void moveSplitter(int y)
{
  RECT rect, status;
  int top = scale(44), bottom;

  GetClientRect(app.window, &rect);
  GetWindowRect(app.status, &status);
  bottom = rect.bottom - (status.bottom - status.top);
  if (bottom <= top)
    return;
  app.split = MulDiv(y - top, 1000, bottom - top);
  app.split = max(150, min(850, app.split));
  layout();
}

/****
 *
 * lists
 *
 ****/

static void setCell(LVITEMW *item, const char *text)
{
  wchar_t *wide = safeWide(text, CELL_BYTES), *tab;

  if (item->cchTextMax <= 0)
  {
    free(wide);
    return;
  }
  item->pszText[0] = L'\0';
  if (wide != NULL)
  {
    for (tab = wide; (tab = wcschr(tab, L'\t')) != NULL;)
      *tab = L' ';
    lstrcpynW(item->pszText, wide, item->cchTextMax);
  }
  free(wide);
}

static void onDisplay(NMLVDISPINFOW *info)
{
  LVITEMW *item = &info->item;

  if (!(item->mask & LVIF_TEXT) || item->iItem < 0)
    return;
  if (info->hdr.hwndFrom == app.lineList)
  {
    if (app.matches != NULL && (size_t)item->iItem < app.matches->lines.count)
      setCell(item, app.matches->lines.items[item->iItem]);
  }
  else if ((size_t)item->iItem < app.view.count)
  {
    const row_t *row = app.view.rows[item->iItem];

    if (item->iSubItem == SORT_COUNT)
      number(row->count, item->pszText, item->cchTextMax);
    else
      setCell(item, item->iSubItem == SORT_TEMPLATE ? rowTemplate(row) : row->sample);
  }
}

/* an empty list tells the user what to do */
static LRESULT onCustomDraw(const NMLVCUSTOMDRAW *draw)
{
  const wchar_t *text;
  HWND list = draw->nmcd.hdr.hwndFrom;
  RECT rect;

  if (draw->nmcd.dwDrawStage == CDDS_PREPAINT)
    return ListView_GetItemCount(list) == 0 ? CDRF_NOTIFYPOSTPAINT : CDRF_DODEFAULT;
  if (draw->nmcd.dwDrawStage != CDDS_POSTPAINT)
    return CDRF_DODEFAULT;

  if (list == app.lineList)
    text = app.thread != NULL ? L"" : L"Select a template and press Enter to find its lines.";
  else if (app.results != NULL)
    text = app.results->row_count > 0 ? L"The filter and the ignore list hide all of the templates."
                                      : L"There are no new templates in these logs.";
  else
    text = app.thread != NULL ? L"" : L"Drop log files here, or select Open logs.";
  GetClientRect(list, &rect);
  SetBkMode(draw->nmcd.hdc, TRANSPARENT);
  SetTextColor(draw->nmcd.hdc, GetSysColor(COLOR_GRAYTEXT));
  DrawTextW(draw->nmcd.hdc, text, -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
  return CDRF_DODEFAULT;
}

static LRESULT onNotify(NMHDR *header)
{
  switch (header->code)
  {
  case LVN_GETDISPINFOW:
    onDisplay((NMLVDISPINFOW *)header);
    break;
  case NM_CUSTOMDRAW:
    if (header->hwndFrom == app.list || header->hwndFrom == app.lineList)
      return onCustomDraw((NMLVCUSTOMDRAW *)header);
    break;
  case LVN_COLUMNCLICK:
    if (header->hwndFrom == app.list)
    {
      int column = ((NMLISTVIEW *)header)->iSubItem;

      app.descending = column == app.sortColumn ? !app.descending : FALSE;
      app.sortColumn = column;
      showSortArrow();
      refreshView();
    }
    break;
  case LVN_ITEMCHANGED:
  case LVN_ODSTATECHANGED:
    if (header->hwndFrom == app.list)
    {
      showDetails();
      updateCommands();
    }
    break;
  case NM_DBLCLK:
    if (header->hwndFrom == app.list)
      showLines();
    break;
  case TCN_SELCHANGE:
    showTab();
    break;
  }
  return 0;
}

static void onContextMenu(HWND from, int x, int y)
{
  if (from != app.list || ListView_GetSelectedCount(app.list) == 0)
    return;
  /* the menu key has no position */
  if (x == -1 && y == -1)
  {
    int item = ListView_GetNextItem(app.list, -1, LVNI_SELECTED);
    RECT rect = { 0 };
    POINT point;

    ListView_EnsureVisible(app.list, item, FALSE);
    ListView_GetItemRect(app.list, item, &rect, LVIR_LABEL);
    point.x = rect.left + scale(20);
    point.y = rect.bottom;
    ClientToScreen(app.list, &point);
    x = point.x;
    y = point.y;
  }
  TrackPopupMenu(GetSubMenu(GetMenu(app.window), 2), TPM_RIGHTBUTTON, x, y, 0, app.window, NULL);
}

/****
 *
 * main window
 *
 ****/

static HWND addControl(const wchar_t *class, const wchar_t *text, DWORD style, DWORD exStyle, int id)
{
  return CreateWindowExW(exStyle, class, text, WS_CHILD | style, 0, 0, 0, 0, app.window,
                         (HMENU)(INT_PTR)id, app.instance, NULL);
}

static void addColumn(HWND list, int index, const wchar_t *text, int width, int format)
{
  LVCOLUMNW column = { 0 };

  column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
  column.pszText = (wchar_t *)text;
  column.cx = scale(width);
  column.fmt = format;
  ListView_InsertColumn(list, index, &column);
}

static int createControls(void)
{
  const DWORD listStyle = WS_TABSTOP | LVS_REPORT | LVS_OWNERDATA | LVS_SHOWSELALWAYS;
  const DWORD listEx = LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER;
  TCITEMW tab = { 0 };

  app.open = addControl(WC_BUTTONW, L"&Open logs...", WS_VISIBLE | WS_TABSTOP, 0, IDM_OPEN);
  app.run = addControl(WC_BUTTONW, L"&Run", WS_VISIBLE | WS_TABSTOP, 0, IDM_RUN);
  app.cluster = addControl(WC_BUTTONW, L"&Cluster", WS_VISIBLE | WS_TABSTOP | BS_CHECKBOX, 0, IDM_CLUSTER);
  app.greedy = addControl(WC_BUTTONW, L"&Greedy", WS_VISIBLE | WS_TABSTOP | BS_CHECKBOX, 0, IDM_GREEDY);
  /* screen readers use the label before the control */
  app.filterLabel = addControl(WC_STATICW, L"F&ilter:", WS_VISIBLE | SS_CENTERIMAGE, 0, IDC_FILTER_LABEL);
  app.filter = addControl(WC_EDITW, L"", WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, IDC_FILTER);
  app.list = addControl(WC_LISTVIEWW, L"Templates", WS_VISIBLE | listStyle, 0, IDC_LIST);
  app.tabs = addControl(WC_TABCONTROLW, L"", WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS, 0, IDC_TABS);
  app.details = addControl(WC_EDITW, L"", WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_READONLY,
                           0, IDC_DETAILS);
  app.lineList = addControl(WC_LISTVIEWW, L"Matching lines", listStyle | LVS_NOCOLUMNHEADER, 0, IDC_LINES);
  app.status = addControl(STATUSCLASSNAMEW, L"", WS_VISIBLE | SBARS_SIZEGRIP | WS_CLIPCHILDREN, 0, IDC_STATUS);
  app.progress = CreateWindowExW(0, PROGRESS_CLASSW, L"", WS_CHILD, 0, 0, 0, 0, app.status, NULL,
                                 app.instance, NULL);
  if (app.open == NULL || app.run == NULL || app.cluster == NULL || app.greedy == NULL ||
      app.filterLabel == NULL || app.filter == NULL || app.list == NULL || app.tabs == NULL ||
      app.details == NULL || app.lineList == NULL || app.status == NULL || app.progress == NULL)
    return FALSE;

  Edit_LimitText(app.filter, 500);
  Edit_LimitText(app.details, 0);
  Edit_SetCueBannerText(app.filter, L"Text in the template or in the first line");
  SendMessageW(app.progress, PBM_SETRANGE32, 0, 1000);
  /* above the tab control */
  SetWindowPos(app.details, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
  SetWindowPos(app.lineList, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);

  tab.mask = TCIF_TEXT;
  tab.pszText = (wchar_t *)L"Details";
  TabCtrl_InsertItem(app.tabs, 0, &tab);
  tab.pszText = (wchar_t *)L"Matching lines";
  TabCtrl_InsertItem(app.tabs, 1, &tab);

  SetWindowTheme(app.list, L"Explorer", NULL);
  SetWindowTheme(app.lineList, L"Explorer", NULL);
  ListView_SetExtendedListViewStyle(app.list, listEx);
  ListView_SetExtendedListViewStyle(app.lineList, listEx);
  /* the first column of a list is always aligned to the left, so make one more
     and remove it */
  addColumn(app.list, 0, L"", 10, LVCFMT_LEFT);
  addColumn(app.list, 1, L"Lines", 90, LVCFMT_RIGHT);
  addColumn(app.list, 2, L"Template", 560, LVCFMT_LEFT);
  addColumn(app.list, 3, L"First line", 1000, LVCFMT_LEFT);
  ListView_DeleteColumn(app.list, 0);
  addColumn(app.lineList, 0, L"Line", 2000, LVCFMT_LEFT);

  setFonts();
  showSortArrow();
  updateCommands();
  showTitle();
  showStatus();
  return TRUE;
}

static void changeDpi(UINT dpi, const RECT *rect)
{
  int widths[COLUMNS], i, lineWidth = ListView_GetColumnWidth(app.lineList, 0);
  UINT old = app.dpi;

  for (i = 0; i < COLUMNS; i++)
    widths[i] = ListView_GetColumnWidth(app.list, i);
  app.dpi = dpi;
  setFonts();
  for (i = 0; i < COLUMNS; i++)
    ListView_SetColumnWidth(app.list, i, MulDiv(widths[i], (int)dpi, (int)old));
  ListView_SetColumnWidth(app.lineList, 0, MulDiv(lineWidth, (int)dpi, (int)old));
  SetWindowPos(app.window, NULL, rect->left, rect->top, rect->right - rect->left,
               rect->bottom - rect->top, SWP_NOZORDER | SWP_NOACTIVATE);
  layout();
}

static void onProgressTimer(void)
{
  uint64_t bytes = (uint64_t)InterlockedCompareExchange64(&app.bytes, 0, 0);

  if (app.totalBytes > 0)
    SendMessageW(app.progress, PBM_SETPOS,
                 bytes >= app.totalBytes ? 1000 : (WPARAM)((double)bytes * 1000 / (double)app.totalBytes), 0);
  showStatus();
}

static int overSplitter(int y)
{
  RECT rect;

  splitterRect(&rect);
  return y >= rect.top && y < rect.bottom;
}

static LRESULT CALLBACK windowProc(HWND window, UINT msg, WPARAM wParam, LPARAM lParam)
{
  switch (msg)
  {
  case WM_CREATE:
    app.window = window;
    app.dpi = GetDpiForWindow(window);
    return createControls() ? 0 : -1;

  case WM_SIZE:
    layout();
    return 0;

  case WM_GETMINMAXINFO:
    if (app.dpi != 0)
    {
      ((MINMAXINFO *)lParam)->ptMinTrackSize.x = scale(640);
      ((MINMAXINFO *)lParam)->ptMinTrackSize.y = scale(400);
    }
    return 0;

  case WM_DPICHANGED:
    changeDpi(HIWORD(wParam), (const RECT *)lParam);
    return 0;

  case WM_COMMAND:
    onCommand(LOWORD(wParam), HIWORD(wParam));
    return 0;

  case WM_NOTIFY:
    return onNotify((NMHDR *)lParam);

  case WM_CONTEXTMENU:
    onContextMenu((HWND)wParam, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
    return 0;

  case WM_DROPFILES:
    dropFiles((HDROP)wParam);
    return 0;

  case WM_TIMER:
    if (wParam == TIMER_PROGRESS)
      onProgressTimer();
    else
    {
      KillTimer(window, TIMER_FILTER);
      refreshView();
    }
    return 0;

  case WM_JOB_DONE:
    jobDone((job_t *)lParam);
    return 0;

  case WM_SETCURSOR:
    if ((HWND)wParam == window && LOWORD(lParam) == HTCLIENT)
    {
      POINT point;

      GetCursorPos(&point);
      ScreenToClient(window, &point);
      if (overSplitter(point.y))
      {
        SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_SIZENS));
        return TRUE;
      }
    }
    break;

  case WM_LBUTTONDOWN:
    if (overSplitter(GET_Y_LPARAM(lParam)))
    {
      app.dragging = TRUE;
      SetCapture(window);
    }
    return 0;

  case WM_MOUSEMOVE:
    if (app.dragging)
      moveSplitter(GET_Y_LPARAM(lParam));
    return 0;

  case WM_LBUTTONUP:
    if (app.dragging)
      ReleaseCapture();
    return 0;

  case WM_CAPTURECHANGED:
    app.dragging = FALSE;
    return 0;

  case WM_CTLCOLORSTATIC:
    /* text that is only for reading must look like text, not like a button */
    if ((HWND)lParam == app.details)
    {
      SetTextColor((HDC)wParam, GetSysColor(COLOR_WINDOWTEXT));
      SetBkColor((HDC)wParam, GetSysColor(COLOR_WINDOW));
      return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    }
    break;

  case WM_CLOSE:
    if (app.closing || !ignoreIsSafe())
      return 0;
    if (app.thread != NULL)
    {
      /* jobDone() closes the window */
      app.closing = TRUE;
      stopJob();
    }
    else
      DestroyWindow(window);
    return 0;

  case WM_DESTROY:
    PostQuitMessage(0);
    return 0;
  }
  return DefWindowProcW(window, msg, wParam, lParam);
}

/****
 *
 * main function
 *
 ****/

/* keys that the lists and the text fields need for themselves */
static int isListKey(HWND focus, MSG *msg, HACCEL keys)
{
  return (focus == app.list || focus == app.lineList) && TranslateAcceleratorW(app.window, keys, msg);
}

/* a field with more than one line keeps Tab and Esc */
static int isDetailsKey(HWND focus, const MSG *msg)
{
  if (focus != app.details || msg->message != WM_KEYDOWN)
    return FALSE;
  if (msg->wParam == VK_TAB)
    SetFocus(GetNextDlgTabItem(app.window, focus, GetKeyState(VK_SHIFT) < 0));
  else if (msg->wParam == VK_ESCAPE)
    onCommand(IDCANCEL, 0);
  else
    return FALSE;
  return TRUE;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR commandLine, int show)
{
  INITCOMMONCONTROLSEX controls = { sizeof(controls), ICC_WIN95_CLASSES | ICC_STANDARD_CLASSES };
  WNDCLASSEXW class = { sizeof(class) };
  textList_t files = { 0 };
  HACCEL keys, listKeys;
  wchar_t **args;
  int count = 0, i;
  MSG msg;

  (void)previous;
  (void)commandLine;
  app.instance = instance;
  app.split = 620;
  app.dpi = GetDpiForSystem();
  optionsInit(&app.options);
  /* the file dialogs are COM programs */
  if (FAILED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)))
    return EXIT_FAILURE;

  InitCommonControlsEx(&controls);
  class.lpfnWndProc = windowProc;
  class.hInstance = instance;
  class.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_APP));
  class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
  class.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
  class.lpszMenuName = MAKEINTRESOURCEW(IDR_MENU);
  class.lpszClassName = CLASS_NAME;
  if (!RegisterClassExW(&class) ||
      CreateWindowExW(0, CLASS_NAME, APP_NAME, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                      CW_USEDEFAULT, CW_USEDEFAULT, scale(1200), scale(760), NULL, NULL, instance,
                      NULL) == NULL)
  {
    MessageBoxW(NULL, L"The window did not open.", APP_NAME, MB_ICONERROR);
    return EXIT_FAILURE;
  }
  keys = LoadAcceleratorsW(instance, MAKEINTRESOURCEW(IDR_KEYS));
  listKeys = LoadAcceleratorsW(instance, MAKEINTRESOURCEW(IDR_LIST_KEYS));
  ShowWindow(app.window, show);
  SetFocus(app.open);

  /* files can also be on the command line */
  if ((args = CommandLineToArgvW(GetCommandLineW(), &count)) != NULL)
  {
    for (i = 1; i < count; i++)
      if (!addPath(&files, args[i]))
        noMemory();
    LocalFree(args);
    setFiles(&files, FALSE);
  }

  while (GetMessageW(&msg, NULL, 0, 0) > 0)
  {
    HWND focus = GetFocus();

    if (TranslateAcceleratorW(app.window, keys, &msg) || isListKey(focus, &msg, listKeys) ||
        isDetailsKey(focus, &msg) || IsDialogMessageW(app.window, &msg))
      continue;
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }

  viewFree(&app.view);
  jobFree(app.results);
  jobFree(app.matches);
  listFree(&app.files);
  listFree(&app.ignore);
  free(app.batches);
  DeleteObject(app.font);
  DeleteObject(app.fixedFont);
  CoUninitialize();
  return (int)msg.wParam;
}
