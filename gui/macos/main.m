/*****
 *
 * Description: Graphical program for macOS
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
 * thread talks to the window only with atomic numbers and one block for the
 * main thread, so it never waits for the window.
 *
 * Log data and file names come from anybody. All of them go through safeText()
 * before AppKit gets them.
 *
 ****/

#import <Cocoa/Cocoa.h>

#include <errno.h>
#include <fcntl.h>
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

#define APP_NAME @"tmpltr"
#define WEB_SITE @"http://www.uberadmin.com/Projects/tmpltr/"

#define PROGRESS_DELAY 0.1

/* most bytes of one text in a list or in the details */
#define CELL_BYTES 1024
#define DETAIL_BYTES 65536

#define SHOWN_ERRORS 8

#define ROW_HEIGHT 20
#define TEXT_SIZE 12

#define KEY_ENTER 0x03
#define KEY_RETURN 0x0d
#define KEY_DELETE 0x7f

/****
 *
 * numbers that the two threads use
 *
 ****/

static atomic_int stopJob;
static atomic_uint_fast64_t jobLines, jobBytes;

/* this runs in the worker thread */
static int onProgress(uint64_t lines, uint64_t bytes, void *user)
{
  (void)user;
  atomic_store_explicit(&jobLines, lines, memory_order_relaxed);
  atomic_store_explicit(&jobBytes, bytes, memory_order_relaxed);
  return atomic_load_explicit(&stopJob, memory_order_relaxed);
}

/****
 *
 * text
 *
 ****/

/* for log data and file names */
static NSString *safe(const char *text, size_t max)
{
  char *copy = safeText(text, max);
  NSString *string = copy != NULL ? [NSString stringWithUTF8String:copy] : nil;

  free(copy);
  return string != nil ? string : @"(not sufficient memory)";
}

/* a number with the separators of the locale */
static NSString *number(uint64_t value)
{
  return [NSNumberFormatter localizedStringFromNumber:@(value) numberStyle:NSNumberFormatterDecimalStyle];
}

/* a whole number from the user, FALSE if it is not from least to most */
static BOOL parseNumber(NSString *text, uint64_t least, uint64_t most, uint64_t *value)
{
  const char *s = [text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet].UTF8String;
  char *end;

  if (s == NULL || s[0] < '0' || s[0] > '9')
    return FALSE;
  errno = 0;
  *value = strtoull(s, &end, 10);
  return errno == 0 && *end == '\0' && *value >= least && *value <= most;
}

/****
 *
 * files
 *
 ****/

typedef BOOL (^writer_t)(FILE *out);

/* Write a new file and then give it the correct name, so that a full disk does
   not destroy the old one. The writers return FALSE if they failed. Returns 0 or
   an errno value. */
static int replaceFile(const char *path, writer_t writer)
{
  char *temp = NULL;
  struct stat old;
  int fd, error = 0;
  FILE *out;

  if (stat(path, &old) != 0)
    old.st_mode = 0;
  else if (!S_ISREG(old.st_mode))
    return EINVAL;
  if (asprintf(&temp, "%s.%08x.tmp", path, arc4random()) == -1)
    return ENOMEM;
  if ((fd = open(temp, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666)) == -1)
  {
    error = errno;
    free(temp);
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
    if (error == 0 && (!writer(out) || fflush(out) != 0 || fsync(fd) != 0))
      error = errno != 0 ? errno : EIO;
    if (fclose(out) != 0 && error == 0)
      error = errno;
  }
  if (error == 0 && rename(temp, path) != 0)
    error = errno;
  if (error != 0)
    unlink(temp);
  free(temp);
  return error;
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

/* The path of a file, or NULL with a text in problems. A pipe or a device could
   keep the worker thread for all time. The library examines the other files. */
static const char *filePath(NSURL *url, NSMutableArray<NSString *> *problems)
{
  const char *path = url.fileURL ? url.fileSystemRepresentation : NULL;
  NSNumber *alias = nil;
  struct stat info;
  NSString *problem = nil;

  if (path == NULL)
    problem = @"This file is not on this computer: ";
  else if (stat(path, &info) == 0 && !S_ISREG(info.st_mode))
    problem = S_ISDIR(info.st_mode) ? @"This is a directory: " : @"This is not a regular file: ";
  /* the Finder makes aliases, and their content is not the log */
  else if (lstat(path, &info) == 0 && S_ISREG(info.st_mode) &&
           [url getResourceValue:&alias forKey:NSURLIsAliasFileKey error:NULL] && alias.boolValue)
    problem = @"This is an alias, select the original file: ";
  if (problem == nil)
    return path;

  if (path == NULL)
    path = url.absoluteString.UTF8String;
  [problems addObject:[problem stringByAppendingString:safe(path != NULL ? path : "", CELL_BYTES)]];
  return NULL;
}

/****
 *
 * views
 *
 ****/

@class Controller;

/* a list with the keys and the menu of tmpltr */
@interface ListView : NSTableView
@property (nonatomic, weak) Controller *owner;
@end

/* the content of the window, it takes files that the user drops */
@interface DropView : NSView
@property (nonatomic, weak) Controller *owner;
@end

@interface MainWindow : NSWindow
@property (nonatomic, weak) Controller *owner;
@end

/* the ignore list before a step, for undo */
@interface Batch : NSObject
@property (nonatomic) size_t count;
@property (nonatomic) BOOL changed;
@end

@implementation Batch
@end

@interface Controller : NSObject <NSApplicationDelegate, NSWindowDelegate, NSToolbarDelegate,
                                  NSTableViewDataSource, NSTableViewDelegate, NSSearchFieldDelegate,
                                  NSMenuItemValidation>
- (BOOL)canDo:(SEL)action;
- (void)openURLs:(NSArray<NSURL *> *)urls add:(BOOL)add;
- (void)copyRowsOf:(NSTableView *)list;
- (void)showLines:(id)sender;
- (void)ignoreSelected:(id)sender;
- (void)escape;
@end

@implementation ListView

- (void)keyDown:(NSEvent *)event
{
  NSString *keys = event.charactersIgnoringModifiers;
  unichar key = keys.length == 1 ? [keys characterAtIndex:0] : 0;
  NSEventModifierFlags modifiers = NSEventModifierFlagCommand | NSEventModifierFlagOption |
                                   NSEventModifierFlagControl;

  /* only the list of templates has a menu */
  if (self.menu != nil && !(event.modifierFlags & modifiers))
  {
    if (key == KEY_RETURN || key == KEY_ENTER)
    {
      [self.owner showLines:self];
      return;
    }
    if (key == KEY_DELETE || key == NSDeleteFunctionKey)
    {
      /* a key that stays down must not ignore all of the list */
      if (!event.ARepeat)
        [self.owner ignoreSelected:self];
      return;
    }
  }
  [super keyDown:event];
}

/* a click on a row that is not selected selects only this row */
- (NSMenu *)menuForEvent:(NSEvent *)event
{
  NSInteger row = [self rowAtPoint:[self convertPoint:event.locationInWindow fromView:nil]];

  if (row < 0)
    return nil;
  if (![self isRowSelected:row])
    [self selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)row] byExtendingSelection:NO];
  return [super menuForEvent:event];
}

- (void)copy:(id)sender
{
  (void)sender;
  [self.owner copyRowsOf:self];
}

- (BOOL)validateUserInterfaceItem:(id<NSValidatedUserInterfaceItem>)item
{
  if (item.action == @selector(copy:))
    return self.numberOfSelectedRows > 0;
  return [super validateUserInterfaceItem:item];
}

@end

@implementation DropView

- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)drag
{
  (void)drag;
  return [self.owner canDo:@selector(openLogs:)] ? NSDragOperationCopy : NSDragOperationNone;
}

- (BOOL)performDragOperation:(id<NSDraggingInfo>)drag
{
  NSArray *urls = [drag.draggingPasteboard readObjectsForClasses:@[ NSURL.class ]
                                                         options:@{ NSPasteboardURLReadingFileURLsOnlyKey : @YES }];

  if (urls.count == 0 || ![self.owner canDo:@selector(openLogs:)])
    return NO;
  [self.owner openURLs:urls add:NO];
  return YES;
}

@end

@implementation MainWindow

/* Esc, if no view used it */
- (void)cancelOperation:(id)sender
{
  (void)sender;
  [self.owner escape];
}

@end

/****
 *
 * controller, all of it is for the main thread
 *
 ****/

@implementation Controller
{
  MainWindow *_window;
  ListView *_list, *_lineList;
  NSTextField *_placeholder, *_linesPlaceholder, *_status;
  NSTextView *_details;
  NSTabView *_tabs;
  NSTabViewItem *_linesTab;
  NSSearchField *_filter;
  NSButton *_open, *_run, *_cluster, *_greedy;
  NSProgressIndicator *_progress;
  NSFont *_font;

  options_t _options;
  textList_t _files;
  textList_t _ignore;
  NSMutableArray<Batch *> *_batches;
  size_t _ignoreUsed;  /* entries that the library used for the results */
  BOOL _ignoreChanged; /* the list is not saved */
  NSURL *_ignoreURL;

  job_t *_results;     /* templates */
  job_t *_matches;     /* lines of one template */
  view_t _view;
  BOOL _updating;      /* the list changes, and not because of the user */

  BOOL _working;       /* the worker thread has a job */
  BOOL _matching;      /* the work is to find lines */
  uint64_t _totalBytes;
  NSTimer *_timer;
  id<NSObject> _activity;

  int _sheets;         /* open dialogs, commands wait until there are none */
  BOOL _closing;       /* the program stops when there is no work */
  BOOL _terminating;   /* macOS waits for an answer */
  NSMutableArray<NSURL *> *_pending; /* files from the Finder that must wait */
}

- (instancetype)init
{
  if ((self = [super init]) != nil)
  {
    optionsInit(&_options);
    _batches = [NSMutableArray array];
    _pending = [NSMutableArray array];
    _font = [NSFont monospacedSystemFontOfSize:TEXT_SIZE weight:NSFontWeightRegular];
  }
  return self;
}

/****
 *
 * messages
 *
 ****/

- (void)sheetOpened
{
  _sheets++;
  [self updateCommands];
}

- (void)sheetClosed
{
  _sheets--;
  [self updateCommands];
  [self openPending];
}

- (void)showAlert:(NSAlert *)alert done:(void (^)(NSModalResponse response))done
{
  [self sheetOpened];
  [alert beginSheetModalForWindow:_window completionHandler:^(NSModalResponse response) {
    [alert.window orderOut:nil];
    if (done != nil)
      done(response);
    [self sheetClosed];
  }];
}

- (void)message:(NSString *)heading body:(NSString *)body
{
  NSAlert *alert = [[NSAlert alloc] init];

  alert.messageText = heading;
  alert.informativeText = body;
  [self showAlert:alert done:nil];
}

- (void)noMemory
{
  [self message:@"Not sufficient memory" body:@"There is not sufficient memory for this operation."];
}

- (void)fileError:(NSString *)what path:(const char *)path error:(int)error
{
  [self message:what body:[NSString stringWithFormat:@"%@\n%s", safe(path, 0), strerror(error)]];
}

/****
 *
 * window state
 *
 ****/

- (void)showTitle
{
  NSString *title = APP_NAME;

  if (_files.count > 0)
  {
    const char *slash = strrchr(_files.items[0], '/');

    title = safe(slash != NULL ? slash + 1 : _files.items[0], CELL_BYTES);
    if (_files.count > 1)
      title = [title stringByAppendingFormat:@" and %@ more", number(_files.count - 1)];
  }
  _window.title = title;
}

- (void)showStatus
{
  NSMutableString *text = [NSMutableString string];

  if (_working)
  {
    [text appendString:atomic_load(&stopJob) ? @"Stopping: " : _matching ? @"Finding lines: " : @"Analyzing: "];
    [text appendFormat:@"%@ lines", number(atomic_load(&jobLines))];
  }
  else if (_results != NULL)
  {
    size_t i, ignored = 0;

    for (i = 0; i < _results->row_count; i++)
      ignored += _results->rows[i].ignored != 0;
    if (_results->cancelled)
      [text appendString:@"STOPPED, not complete  |  "];
    if (_results->dropped > 0)
      [text appendFormat:@"LIMIT: %@ lines are not in the list  |  ", number(_results->dropped)];
    [text appendFormat:@"%@ lines  |  %@ templates  |  %@ shown  |  %@ ignored now  |  %@ in ignore list%@",
                       number(_results->line_count), number(_results->row_count), number(_view.count),
                       number(ignored), number(_ignore.count), _ignoreChanged ? @" (not saved)" : @""];
    /* the library did not collect these templates */
    if (_ignore.count < _ignoreUsed)
      [text appendString:@"  |  Ignore list changed, select Run"];
  }
  else
  {
    [text appendString:@"Ready"];
    if (_ignore.count > 0)
      [text appendFormat:@"  |  %@ in ignore list", number(_ignore.count)];
  }
  _status.stringValue = text;
  _status.toolTip = text;
}

/* the menus and the buttons ask this, and each command asks it again */
- (BOOL)canDo:(SEL)action
{
  BOOL ready = _sheets == 0 && !_closing, idle = ready && !_working;
  BOOL selected = _list.numberOfSelectedRows > 0;

  if (action == @selector(openLogs:) || action == @selector(addLogs:) ||
      action == @selector(toggleCluster:) || action == @selector(toggleGreedy:) ||
      action == @selector(showSettings:) || action == @selector(loadIgnore:))
    return idle;
  if (action == @selector(run:))
    return idle && _files.count > 0;
  if (action == @selector(stop:))
    return _working && !atomic_load(&stopJob);
  if (action == @selector(saveIgnore:) || action == @selector(saveIgnoreAs:))
    return ready && (_ignore.count > 0 || _ignoreChanged);
  if (action == @selector(exportView:))
    return idle && _view.count > 0;
  if (action == @selector(ignoreSelected:) || action == @selector(showLines:))
    return idle && selected;
  if (action == @selector(clearIgnore:))
    return idle && _ignore.count > 0;
  if (action == @selector(undoStep:))
    return [self textUndo] != nil ? [self textUndo].canUndo : idle && _batches.count > 0;
  if (action == @selector(redoStep:))
    return [self textUndo].canRedo;
  if (action == @selector(find:) || action == @selector(showFields:))
    return ready;
  return YES;
}

- (BOOL)validateMenuItem:(NSMenuItem *)item
{
  if (item.action == @selector(toggleCluster:))
    item.state = _options.cluster ? NSControlStateValueOn : NSControlStateValueOff;
  else if (item.action == @selector(toggleGreedy:))
    item.state = _options.greedy ? NSControlStateValueOn : NSControlStateValueOff;
  return [self canDo:item.action];
}

- (void)updateCommands
{
  _open.enabled = [self canDo:@selector(openLogs:)];
  _run.title = _working ? @"Stop" : @"Run";
  _run.action = _working ? @selector(stop:) : @selector(run:);
  _run.enabled = [self canDo:_run.action];
  _cluster.enabled = _greedy.enabled = [self canDo:@selector(toggleCluster:)];
  _progress.hidden = !_working;
}

/* an empty list tells the user what to do */
- (void)showPlaceholders
{
  NSString *text = @"Drop log files here, or select Open.";

  if (_results != NULL && _results->row_count > 0)
    text = @"The filter and the ignore list hide all of the templates.";
  else if (_results != NULL)
    text = @"There are no new templates in these logs.";
  else if (_working)
    text = @"Analyzing";
  _placeholder.stringValue = text;
  _placeholder.hidden = _view.count > 0;
  _list.usesAlternatingRowBackgroundColors = _view.count > 0;
  _linesPlaceholder.hidden = _matches != NULL && _matches->lines.count > 0;
  _lineList.usesAlternatingRowBackgroundColors = _linesPlaceholder.hidden;
}

- (const row_t *)currentRow
{
  NSInteger row = _list.selectedRow;

  return row >= 0 && (size_t)row < _view.count ? _view.rows[row] : NULL;
}

- (void)showDetails
{
  const row_t *row = [self currentRow];
  NSMutableAttributedString *text = [[NSMutableAttributedString alloc] init];
  NSDictionary *normal = @{ NSFontAttributeName : _font, NSForegroundColorAttributeName : NSColor.textColor };
  NSDictionary *bold = @{ NSFontAttributeName : [NSFont boldSystemFontOfSize:TEXT_SIZE],
                          NSForegroundColorAttributeName : NSColor.textColor };
  void (^add)(NSString *, NSString *) = ^(NSString *title, NSString *body) {
    NSString *start = text.length > 0 ? @"\n\n" : @"";

    [text appendAttributedString:[[NSAttributedString alloc]
                                   initWithString:[NSString stringWithFormat:@"%@%@\n", start, title]
                                       attributes:bold]];
    [text appendAttributedString:[[NSAttributedString alloc] initWithString:body attributes:normal]];
  };

  if (row != NULL)
  {
    add(@"Lines", number(row->count));
    if (row->clustered != NULL)
      add(@"Clustered", safe(row->clustered, DETAIL_BYTES));
    add(@"Template", safe(row->pattern, DETAIL_BYTES));
    add(@"First line", safe(row->sample, DETAIL_BYTES));
    if (strlen(rowTemplate(row)) > DETAIL_BYTES || strlen(row->pattern) > DETAIL_BYTES)
      add(@"Note", @"This template is too long to show in full. Export it to see all of it.");
  }
  [_details.textStorage setAttributedString:text];
  [_details scrollPoint:NSZeroPoint];
}

- (void)tableViewSelectionDidChange:(NSNotification *)notification
{
  if (_updating || notification.object != _list)
    return;
  [self showDetails];
  [self updateCommands];
}

- (void)selectRow:(size_t)row
{
  if (row >= _view.count)
    return;
  [_list selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
  [_list scrollRowToVisible:(NSInteger)row];
}

/* make the list again after a change of the results, the filter or the order */
- (void)refreshView
{
  const row_t *row = [self currentRow];
  NSSortDescriptor *order = _list.sortDescriptors.firstObject;
  size_t i;

  if (!viewUpdate(&_view, _results, _filter.stringValue.UTF8String, order.key.intValue, !order.ascending))
    [self noMemory];

  _updating = YES;
  [_list deselectAll:nil];
  [_list reloadData];
  for (i = 0; row != NULL && i < _view.count; i++)
    if (_view.rows[i] == row)
    {
      [self selectRow:i];
      break;
    }
  _updating = NO;
  [self showPlaceholders];
  [self showDetails];
  [self showStatus];
  [self updateCommands];
}

- (void)setMatches:(job_t *)job
{
  NSString *title = @"Matching lines";
  size_t i, longest = 0;

  jobFree(_matches);
  _matches = job;
  if (job != NULL)
  {
    NSString *first = job->matches > job->lines.count ?
      [NSString stringWithFormat:@"first %@ of ", number(job->lines.count)] : @"";

    title = [title stringByAppendingFormat:@" (%@%@%@)", first, number(job->matches),
                                           job->cancelled ? @", stopped" : @""];
    for (i = 0; i < job->lines.count; i++)
      longest = MAX(longest, strnlen(job->lines.items[i], CELL_BYTES));
  }
  _linesTab.label = title;
  [_lineList deselectAll:nil];
  [_lineList reloadData];
  /* the longest line sets how far the user can scroll */
  _lineList.tableColumns[0].width = MAX(_lineList.enclosingScrollView.contentSize.width - 40,
                                        (double)(longest + 2) * _font.maximumAdvancement.width);
  [_lineList scrollRowToVisible:0];
  [self showPlaceholders];
}

/****
 *
 * lists
 *
 ****/

- (NSInteger)numberOfRowsInTableView:(NSTableView *)list
{
  size_t count = list == _list ? _view.count : _matches != NULL ? _matches->lines.count : 0;

  return (NSInteger)count;
}

/* the text of a row is made only when it comes on the screen */
- (NSView *)tableView:(NSTableView *)list viewForTableColumn:(NSTableColumn *)column row:(NSInteger)row
{
  NSTableCellView *cell = [list makeViewWithIdentifier:column.identifier owner:nil];
  NSString *text = @"";

  if (cell == nil)
  {
    NSTextField *label = [NSTextField labelWithString:@""];

    cell = [[NSTableCellView alloc] init];
    cell.identifier = column.identifier;
    label.font = _font;
    label.lineBreakMode = NSLineBreakByTruncatingTail;
    if (list == _list && column.identifier.intValue == SORT_COUNT)
      label.alignment = NSTextAlignmentRight;
    label.translatesAutoresizingMaskIntoConstraints = NO;
    [cell addSubview:label];
    cell.textField = label;
    [NSLayoutConstraint activateConstraints:@[
      [label.leadingAnchor constraintEqualToAnchor:cell.leadingAnchor],
      [label.trailingAnchor constraintEqualToAnchor:cell.trailingAnchor],
      [label.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor]
    ]];
  }

  if (list == _lineList)
  {
    if (_matches != NULL && (size_t)row < _matches->lines.count)
      text = safe(_matches->lines.items[row], CELL_BYTES);
  }
  else if ((size_t)row < _view.count)
  {
    const row_t *item = _view.rows[row];
    int index = column.identifier.intValue;

    text = index == SORT_COUNT ? number(item->count) :
           safe(index == SORT_TEMPLATE ? rowTemplate(item) : item->sample, CELL_BYTES);
  }
  cell.textField.stringValue = [text stringByReplacingOccurrencesOfString:@"\t" withString:@" "];
  return cell;
}

/* AppKit shows the arrow, and viewUpdate() sorts */
- (void)tableView:(NSTableView *)list sortDescriptorsDidChange:(NSArray<NSSortDescriptor *> *)before
{
  (void)before;
  if (list == _list)
    [self refreshView];
}

- (void)copyRowsOf:(NSTableView *)list
{
  NSMutableString *text = [NSMutableString string];

  [list.selectedRowIndexes enumerateIndexesUsingBlock:^(NSUInteger i, BOOL *stop) {
    (void)stop;
    if (list == self->_list && i < self->_view.count)
    {
      const row_t *row = self->_view.rows[i];

      [text appendFormat:@"%llu\t%@\t%@\n", (unsigned long long)row->count, safe(rowTemplate(row), 0),
                         safe(row->sample, 0)];
    }
    else if (list == self->_lineList && self->_matches != NULL && i < self->_matches->lines.count)
      [text appendFormat:@"%@\n", safe(self->_matches->lines.items[i], 0)];
  }];
  if (text.length == 0)
    return;
  [NSPasteboard.generalPasteboard clearContents];
  [NSPasteboard.generalPasteboard setString:text forType:NSPasteboardTypeString];
}

/****
 *
 * jobs
 *
 ****/

/* the job belongs to the worker thread until jobDone */
- (void)startJob:(job_t *)job
{
  job->progress = onProgress;
  _matching = job->match != NULL;
  _totalBytes = filesSize(&job->files);
  atomic_store(&stopJob, FALSE);
  atomic_store(&jobLines, 0);
  atomic_store(&jobBytes, 0);
  _working = YES;
  _progress.doubleValue = 0;

  /* without this, macOS makes the program slow when its window is not visible */
  _activity = [NSProcessInfo.processInfo beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep
                                                           reason:@"Analyzing logs"];
  /* the common modes also include an open menu */
  _timer = [NSTimer timerWithTimeInterval:PROGRESS_DELAY repeats:YES block:^(NSTimer *timer) {
    (void)timer;
    if (self->_totalBytes > 0)
      self->_progress.doubleValue = MIN(1.0, (double)atomic_load(&jobBytes) / (double)self->_totalBytes);
    [self showStatus];
  }];
  [NSRunLoop.mainRunLoop addTimer:_timer forMode:NSRunLoopCommonModes];

  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    jobRun(job);
    dispatch_async(dispatch_get_main_queue(), ^{
      [self jobDone:job];
    });
  });
  [self showStatus];
  [self showPlaceholders];
  [self updateCommands];
}

- (void)runAnalysis
{
  job_t *job;

  if (_working || _files.count == 0)
    return;
  if ((job = jobNew()) == NULL || !listCopy(&job->files, &_files) || !listCopy(&job->ignore, &_ignore))
  {
    jobFree(job);
    [self noMemory];
    return;
  }
  job->options = _options;
  [self startJob:job];
}

- (void)run:(id)sender
{
  (void)sender;
  if ([self canDo:_cmd])
    [self runAnalysis];
}

- (void)stop:(id)sender
{
  (void)sender;
  if (!_working)
    return;
  atomic_store(&stopJob, TRUE);
  [self showStatus];
  [self updateCommands];
}

/* find the lines in the files and with the options that made the results */
- (void)showLines:(id)sender
{
  const row_t *row = [self currentRow];
  job_t *job;

  (void)sender;
  if (row == NULL || ![self canDo:_cmd])
    return;
  if ((job = jobNew()) == NULL || !listCopy(&job->files, &_results->files) ||
      (job->match = strdup(row->pattern)) == NULL)
  {
    jobFree(job);
    [self noMemory];
    return;
  }
  job->options = _results->options;
  [self startJob:job];
  [self setMatches:NULL];
  [_tabs selectTabViewItemAtIndex:1];
}

/* a double click, but not on the top of a column */
- (void)onDoubleClick:(id)sender
{
  if (_list.clickedRow >= 0)
    [self showLines:sender];
}

- (void)showJobErrors:(const job_t *)job
{
  NSMutableArray<NSString *> *lines = [NSMutableArray array];
  size_t i;

  if (!job->out_of_memory && job->errors.count == 0)
    return;
  if (job->out_of_memory)
    [lines addObject:@"There was not sufficient memory."];
  for (i = 0; i < job->errors.count && i < SHOWN_ERRORS; i++)
    [lines addObject:safe(job->errors.items[i], CELL_BYTES)];
  if (job->errors.count > SHOWN_ERRORS)
    [lines addObject:[NSString stringWithFormat:@"\nand %@ more", number(job->errors.count - SHOWN_ERRORS)]];
  [self message:@"The result is possibly not complete" body:[lines componentsJoinedByString:@"\n"]];
}

- (void)jobDone:(job_t *)job
{
  _working = NO;
  [_timer invalidate];
  _timer = nil;
  [NSProcessInfo.processInfo endActivity:_activity];
  _activity = nil;

  if (_closing)
  {
    jobFree(job);
    [self exit];
    return;
  }

  if (job->match != NULL)
  {
    [self setMatches:job];
    [self showStatus];
    [self updateCommands];
  }
  else
  {
    /* the view has pointers to the old results */
    _view.count = 0;
    _updating = YES;
    [_list deselectAll:nil];
    _updating = NO;
    jobFree(_results);
    _results = job;
    _ignoreUsed = job->ignore.count;
    [self setMatches:NULL];
    [_tabs selectTabViewItemAtIndex:0];
    if (!jobApplyIgnore(job, &_ignore))
      [self noMemory];
    [self refreshView];
  }
  [self showJobErrors:job];
  [self openPending];
}

/****
 *
 * open and save
 *
 ****/

- (void)openURLs:(NSArray<NSURL *> *)urls add:(BOOL)add
{
  NSMutableArray<NSString *> *problems = [NSMutableArray array];
  textList_t files = { 0 };
  BOOL ok = TRUE;

  for (NSURL *url in urls)
  {
    const char *path = filePath(url, problems);

    if (path != NULL && !listAdd(&files, path, strlen(path)))
      ok = FALSE;
  }
  if (files.count > 0)
  {
    if (!add)
      listFree(&_files);
    if (!listCopy(&_files, &files))
      ok = FALSE;
    [self showTitle];
    [self runAnalysis];
  }
  listFree(&files);
  [self updateCommands];
  if (!ok)
    [self noMemory];
  if (problems.count > SHOWN_ERRORS)
  {
    NSString *more = [NSString stringWithFormat:@"\nand %@ more", number(problems.count - SHOWN_ERRORS)];

    [problems removeObjectsInRange:NSMakeRange(SHOWN_ERRORS, problems.count - SHOWN_ERRORS)];
    [problems addObject:more];
  }
  if (problems.count > 0)
    [self message:@"Some files were not opened" body:[problems componentsJoinedByString:@"\n"]];
}

/* files from the Finder, the Dock or the open command can come at all times */
- (void)application:(NSApplication *)application openURLs:(NSArray<NSURL *> *)urls
{
  (void)application;
  [_pending addObjectsFromArray:urls];
  [self openPending];
}

- (void)openPending
{
  NSArray<NSURL *> *urls = [_pending copy];

  if (urls.count == 0 || ![self canDo:@selector(openLogs:)])
    return;
  [_pending removeAllObjects];
  [self openURLs:urls add:NO];
}

- (void)selectFiles:(NSString *)title many:(BOOL)many done:(void (^)(NSArray<NSURL *> *urls))done
{
  NSOpenPanel *panel = [NSOpenPanel openPanel];

  panel.message = title;
  panel.allowsMultipleSelection = many;
  panel.canChooseDirectories = NO;
  /* the program does not follow links, see filePath() */
  panel.resolvesAliases = NO;
  [self sheetOpened];
  [panel beginSheetModalForWindow:_window completionHandler:^(NSModalResponse response) {
    [panel orderOut:nil];
    [self sheetClosed];
    if (response == NSModalResponseOK)
      done(panel.URLs);
  }];
}

- (void)openLogs:(id)sender
{
  (void)sender;
  if ([self canDo:_cmd])
    [self selectFiles:@"Open logs" many:YES done:^(NSArray<NSURL *> *urls) {
      [self openURLs:urls add:NO];
    }];
}

- (void)addLogs:(id)sender
{
  (void)sender;
  if ([self canDo:_cmd])
    [self selectFiles:@"Add logs" many:YES done:^(NSArray<NSURL *> *urls) {
      [self openURLs:urls add:YES];
    }];
}

/* done gets nil if the user did not select a name */
- (void)selectName:(NSString *)title name:(NSString *)name directory:(NSURL *)directory
              done:(void (^)(NSURL *url))done
{
  NSSavePanel *panel = [NSSavePanel savePanel];

  panel.message = title;
  panel.nameFieldStringValue = name;
  if (directory != nil)
    panel.directoryURL = directory;
  [self sheetOpened];
  [panel beginSheetModalForWindow:_window completionHandler:^(NSModalResponse response) {
    [panel orderOut:nil];
    done(response == NSModalResponseOK ? panel.URL : nil);
    [self sheetClosed];
  }];
}

- (BOOL)saveFile:(NSURL *)url writer:(writer_t)writer
{
  const char *path = url.fileSystemRepresentation;
  /* if the name is a symlink, keep it and replace the file that it points to */
  char *real = realpath(path, NULL);
  int error = replaceFile(real != NULL ? real : path, writer);

  free(real);
  if (error != 0)
    [self fileError:@"The file was not saved" path:path error:error];
  return error == 0;
}

/* the tag of the menu item is the type */
- (void)exportView:(NSMenuItem *)sender
{
  int format = (int)sender.tag;

  if (![self canDo:_cmd])
    return;
  [self selectName:@"Export the templates shown" name:format == EXPORT_CSV ? @"templates.csv" : @"templates.txt"
         directory:nil done:^(NSURL *url) {
    /* the user can also type the extension */
    BOOL csv = [url.pathExtension caseInsensitiveCompare:@"csv"] == NSOrderedSame;

    if (url != nil)
      [self saveFile:url writer:^BOOL(FILE *out) {
        return viewExport(&self->_view, csv ? EXPORT_CSV : format, out);
      }];
  }];
}

/****
 *
 * ignore list
 *
 ****/

- (BOOL)writeIgnore:(NSURL *)url
{
  if (![self saveFile:url writer:^BOOL(FILE *out) { return listSave(&self->_ignore, out); }])
    return FALSE;
  _ignoreURL = url;
  _ignoreChanged = NO;
  /* the file is now different from the list before each step */
  for (Batch *batch in _batches)
    batch.changed = YES;
  [self showStatus];
  [self updateCommands];
  return TRUE;
}

- (void)saveIgnore:(BOOL)ask done:(void (^)(BOOL saved))done
{
  if (!ask && _ignoreURL != nil)
  {
    done([self writeIgnore:_ignoreURL]);
    return;
  }
  [self selectName:@"Save ignore list" name:_ignoreURL != nil ? _ignoreURL.lastPathComponent : @"ignore.txt"
         directory:_ignoreURL.URLByDeletingLastPathComponent done:^(NSURL *url) {
    done(url != nil && [self writeIgnore:url]);
  }];
}

- (void)saveIgnore:(id)sender
{
  (void)sender;
  if ([self canDo:_cmd])
    [self saveIgnore:NO done:^(BOOL saved) { (void)saved; }];
}

- (void)saveIgnoreAs:(id)sender
{
  (void)sender;
  if ([self canDo:_cmd])
    [self saveIgnore:YES done:^(BOOL saved) { (void)saved; }];
}

/* ask the user if the next step would lose the list */
- (void)afterIgnoreIsSafe:(void (^)(BOOL ok))next
{
  NSAlert *alert;

  if (!_ignoreChanged)
  {
    next(YES);
    return;
  }
  alert = [[NSAlert alloc] init];
  alert.messageText = @"Save the ignore list?";
  alert.informativeText = @"The ignore list has changes that are not saved.";
  [alert addButtonWithTitle:@"Save"];
  [alert addButtonWithTitle:@"Cancel"];
  [alert addButtonWithTitle:@"Do Not Save"].hasDestructiveAction = YES;
  [self showAlert:alert done:^(NSModalResponse response) {
    if (response == NSAlertFirstButtonReturn)
      [self saveIgnore:NO done:next];
    else
      next(response == NSAlertThirdButtonReturn);
  }];
}

- (void)ignoreListChanged
{
  if (_results != NULL && !jobApplyIgnore(_results, &_ignore))
    [self noMemory];
  [self refreshView];
}

- (void)loadIgnoreURL:(NSURL *)url
{
  NSMutableArray<NSString *> *problems = [NSMutableArray array];
  const char *path = filePath(url, problems);
  size_t before = _ignore.count;
  BOOL ok = FALSE;
  int error;
  FILE *in;

  if (path == NULL)
  {
    [self message:@"The ignore list was not loaded" body:problems.firstObject];
    return;
  }
  if ((in = fopen(path, "rbe")) != NULL)
    ok = listLoad(&_ignore, in);
  error = errno;
  if (in != NULL)
    fclose(in);
  if (!ok)
  {
    [self fileError:@"The ignore list was not loaded" path:path error:error];
    return;
  }
  /* Save must not write the entries of two lists to one of the files */
  _ignoreURL = before == 0 ? url : nil;
  if (before > 0)
    _ignoreChanged = YES;
  /* undo is only for steps after the load */
  [_batches removeAllObjects];
  [self ignoreListChanged];
}

- (void)loadIgnore:(id)sender
{
  (void)sender;
  if ([self canDo:_cmd])
    [self selectFiles:@"Load ignore list" many:NO done:^(NSArray<NSURL *> *urls) {
      [self loadIgnoreURL:urls.firstObject];
    }];
}

- (void)ignoreSelected:(id)sender
{
  NSIndexSet *selected = [_list.selectedRowIndexes copy];
  Batch *batch = [[Batch alloc] init];
  __block BOOL ok = TRUE, comments = FALSE;

  (void)sender;
  if (![self canDo:_cmd])
    return;
  batch.count = _ignore.count;
  batch.changed = _ignoreChanged;
  [selected enumerateIndexesUsingBlock:^(NSUInteger i, BOOL *stop) {
    const char *pattern = i < self->_view.count ? self->_view.rows[i]->pattern : NULL;

    if (pattern != NULL && pattern[0] == '#')
      comments = TRUE;
    else if (pattern != NULL)
      ok = listAdd(&self->_ignore, pattern, strlen(pattern));
    *stop = !ok;
  }];
  if (!ok)
  {
    listTruncate(&_ignore, batch.count);
    [self noMemory];
  }
  if (_ignore.count > batch.count)
  {
    [_batches addObject:batch];
    _ignoreChanged = YES;
    [self ignoreListChanged];
    /* go on with the next template */
    if (_view.count > 0)
      [self selectRow:MIN(selected.firstIndex, _view.count - 1)];
  }
  if (comments)
    [self message:@"Not in the ignore list"
             body:@"A template that starts with # cannot be in an ignore list, because # starts a comment."];
}

/* the undo steps of a text field that has the focus, or nil */
- (NSUndoManager *)textUndo
{
  NSResponder *focus = NSApp.keyWindow.firstResponder;

  return [focus isKindOfClass:NSText.class] && ((NSText *)focus).editable ? focus.undoManager : nil;
}

- (void)undoStep:(id)sender
{
  NSUndoManager *text = [self textUndo];
  Batch *batch = _batches.lastObject;

  (void)sender;
  if (![self canDo:_cmd])
    return;
  if (text != nil)
  {
    [text undo];
    return;
  }
  [_batches removeLastObject];
  listTruncate(&_ignore, batch.count);
  _ignoreChanged = batch.changed;
  [self ignoreListChanged];
}

- (void)redoStep:(id)sender
{
  (void)sender;
  if ([self canDo:_cmd])
    [[self textUndo] redo];
}

- (void)clearIgnore:(id)sender
{
  (void)sender;
  if (![self canDo:_cmd])
    return;
  [self afterIgnoreIsSafe:^(BOOL ok) {
    if (!ok)
      return;
    listFree(&self->_ignore);
    [self->_batches removeAllObjects];
    self->_ignoreURL = nil;
    self->_ignoreChanged = NO;
    [self ignoreListChanged];
  }];
}

/****
 *
 * other commands
 *
 ****/

- (void)toggleCluster:(id)sender
{
  (void)sender;
  if ([self canDo:_cmd])
  {
    _options.cluster = !_options.cluster;
    [self runAnalysis];
  }
  _cluster.state = _options.cluster ? NSControlStateValueOn : NSControlStateValueOff;
}

- (void)toggleGreedy:(id)sender
{
  (void)sender;
  if ([self canDo:_cmd])
  {
    _options.greedy = !_options.greedy;
    [self runAnalysis];
  }
  _greedy.state = _options.greedy ? NSControlStateValueOn : NSControlStateValueOff;
}

- (void)filterChanged:(id)sender
{
  (void)sender;
  [self refreshView];
}

- (void)find:(id)sender
{
  (void)sender;
  [_window makeFirstResponder:_filter];
}

/* Esc: stop the work, or else remove the filter */
- (void)escape
{
  if (_working)
    [self stop:nil];
  else if (_filter.stringValue.length > 0)
  {
    _filter.stringValue = @"";
    [self refreshView];
  }
}

- (BOOL)control:(NSControl *)control textView:(NSTextView *)view doCommandBySelector:(SEL)command
{
  (void)view;
  if (control != _filter || command != @selector(cancelOperation:))
    return NO;
  [self escape];
  return YES;
}

/* a table of labels with two columns, for a dialog */
static NSGridView *newGrid(NSArray<NSArray<NSView *> *> *rows)
{
  NSGridView *grid = [NSGridView gridViewWithViews:rows];

  grid.rowSpacing = 6;
  grid.columnSpacing = 12;
  grid.rowAlignment = NSGridRowAlignmentFirstBaseline;
  grid.frame = (NSRect){ NSZeroPoint, grid.fittingSize };
  return grid;
}

- (void)askSettings:(NSArray<NSString *> *)values problem:(NSString *)problem
{
  NSArray<NSString *> *titles = @[ @"Cluster depth", @"Most templates", @"Most memory in MB" ];
  NSArray<NSString *> *hints = @[ @"Lines to examine for each template", @"0 is no limit", @"0 is no limit" ];
  NSMutableArray<NSArray<NSView *> *> *rows = [NSMutableArray array];
  NSMutableArray<NSTextField *> *fields = [NSMutableArray array];
  NSAlert *alert = [[NSAlert alloc] init];
  NSUInteger i;

  for (i = 0; i < titles.count; i++)
  {
    NSTextField *field = [NSTextField textFieldWithString:values[i]];

    [field.widthAnchor constraintEqualToConstant:100].active = YES;
    field.alignment = NSTextAlignmentRight;
    field.toolTip = field.placeholderString = hints[i];
    field.accessibilityLabel = titles[i];
    [fields addObject:field];
    [rows addObject:@[ [NSTextField labelWithString:titles[i]], field ]];
  }
  alert.messageText = @"Settings";
  alert.informativeText = problem != nil ? problem :
    @"New settings apply at the next run. For the two limits, 0 is no limit.";
  alert.accessoryView = newGrid(rows);
  [alert addButtonWithTitle:@"OK"];
  [alert addButtonWithTitle:@"Cancel"];
  alert.window.initialFirstResponder = fields[0];
  [self showAlert:alert done:^(NSModalResponse response) {
    uint64_t depth, templates, memory;
    NSString *wrong = nil;

    if (response != NSAlertFirstButtonReturn)
      return;
    if (!parseNumber(fields[0].stringValue, 1, TMPLTR_MAX_CLUSTER_DEPTH, &depth))
      wrong = [NSString stringWithFormat:@"The cluster depth must be a number from 1 to %d.",
                                         TMPLTR_MAX_CLUSTER_DEPTH];
    else if (!parseNumber(fields[1].stringValue, 0, INT_MAX, &templates) ||
             !parseNumber(fields[2].stringValue, 0, INT_MAX, &memory))
      wrong = [NSString stringWithFormat:@"The limits must be numbers from 0 to %d.", INT_MAX];
    if (wrong != nil)
    {
      [self askSettings:[fields valueForKey:@"stringValue"] problem:wrong];
      return;
    }
    self->_options.cluster_depth = (int)depth;
    self->_options.max_templates = templates;
    self->_options.max_memory = memory * 1048576;
  }];
}

- (void)showSettings:(id)sender
{
  (void)sender;
  if ([self canDo:_cmd])
    [self askSettings:@[ @(_options.cluster_depth).stringValue, @(_options.max_templates).stringValue,
                         @(_options.max_memory / 1048576).stringValue ]
              problem:nil];
}

- (void)showFields:(id)sender
{
  static const char *const fields[][2] = {
    { "%s", "text" }, { "%c", "one character" }, { "%d", "integer" },
    { "%f", "number with a decimal point" }, { "%x", "hexadecimal number" },
    { "%i", "IPv4 address" }, { "%I", "IPv6 address" }, { "%m", "MAC address" },
    { "%D", "syslog date and time" }, { "%t", "ISO date and time" }, { "%b", "BASE64 data" }
  };
  NSMutableArray<NSArray<NSView *> *> *rows = [NSMutableArray array];
  NSAlert *alert = [[NSAlert alloc] init];
  size_t i;

  (void)sender;
  if (![self canDo:_cmd])
    return;
  for (i = 0; i < sizeof(fields) / sizeof(fields[0]); i++)
  {
    NSTextField *type = [NSTextField labelWithString:@(fields[i][0])];

    type.font = _font;
    [rows addObject:@[ type, [NSTextField labelWithString:@(fields[i][1])] ]];
  }
  alert.messageText = @"Field types";
  alert.informativeText =
    @"A template shows the type of each field. If Cluster is on, a field that has the same value in "
    @"all of its examined lines shows that value. The cluster depth sets how many lines are examined.";
  alert.accessoryView = newGrid(rows);
  [self showAlert:alert done:nil];
}

- (void)showAbout:(id)sender
{
  NSString *text = @"This program is free software with the GNU General Public License, version 3 or later.\n";
  NSDictionary *normal = @{ NSFontAttributeName : [NSFont systemFontOfSize:NSFont.smallSystemFontSize],
                            NSForegroundColorAttributeName : NSColor.labelColor };
  NSMutableDictionary *link = [normal mutableCopy];
  NSMutableAttributedString *credits = [[NSMutableAttributedString alloc] initWithString:text attributes:normal];

  (void)sender;
  link[NSLinkAttributeName] = [NSURL URLWithString:WEB_SITE];
  [credits appendAttributedString:[[NSAttributedString alloc] initWithString:WEB_SITE attributes:link]];
  [NSApp orderFrontStandardAboutPanelWithOptions:@{
    NSAboutPanelOptionApplicationName : APP_NAME,
    NSAboutPanelOptionApplicationVersion : @(tmpltr_version()),
    NSAboutPanelOptionVersion : @"",
    NSAboutPanelOptionCredits : credits
  }];
}

/****
 *
 * close
 *
 ****/

- (void)exit
{
  if (_terminating)
    [NSApp replyToApplicationShouldTerminate:YES];
  else
    [NSApp terminate:nil];
}

/* save the ignore list and stop the work, and then stop the program */
- (void)close
{
  [self afterIgnoreIsSafe:^(BOOL ok) {
    if (ok)
    {
      self->_closing = YES;
      /* jobDone stops the program */
      if (self->_working)
        [self stop:nil];
      else
        [self exit];
    }
    else if (self->_terminating)
    {
      self->_terminating = NO;
      [NSApp replyToApplicationShouldTerminate:NO];
    }
  }];
}

- (BOOL)windowShouldClose:(NSWindow *)window
{
  (void)window;
  if (_sheets == 0 && !_closing)
    [self close];
  return NO;
}

- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)application
{
  (void)application;
  if (!_working && (_closing || (_sheets == 0 && !_ignoreChanged)))
    return NSTerminateNow;
  /* a dialog is open */
  if (_sheets > 0)
  {
    NSBeep();
    return NSTerminateCancel;
  }
  _terminating = YES;
  if (!_closing)
    [self close];
  return NSTerminateLater;
}

/****
 *
 * menus
 *
 ****/

static NSMenuItem *addItem(NSMenu *menu, NSString *title, SEL action, NSString *key)
{
  return [menu addItemWithTitle:title action:action keyEquivalent:key];
}

static NSMenu *addMenu(NSMenu *bar, NSString *title)
{
  NSMenu *menu = [[NSMenu alloc] initWithTitle:title];

  [bar addItemWithTitle:title action:NULL keyEquivalent:@""].submenu = menu;
  return menu;
}

- (void)createMenus
{
  NSMenu *bar = [[NSMenu alloc] init], *menu, *types;
  NSString *delete = [NSString stringWithFormat:@"%C", (unichar)NSBackspaceCharacter];
  NSString *help = [NSString stringWithFormat:@"%C", (unichar)NSF1FunctionKey];

  menu = addMenu(bar, APP_NAME);
  addItem(menu, @"About tmpltr", @selector(showAbout:), @"");
  [menu addItem:NSMenuItem.separatorItem];
  addItem(menu, @"Settings…", @selector(showSettings:), @",");
  [menu addItem:NSMenuItem.separatorItem];
  NSApp.servicesMenu = addMenu(menu, @"Services");
  [menu addItem:NSMenuItem.separatorItem];
  addItem(menu, @"Hide tmpltr", @selector(hide:), @"h");
  addItem(menu, @"Hide Others", @selector(hideOtherApplications:), @"h").keyEquivalentModifierMask =
    NSEventModifierFlagCommand | NSEventModifierFlagOption;
  addItem(menu, @"Show All", @selector(unhideAllApplications:), @"");
  [menu addItem:NSMenuItem.separatorItem];
  addItem(menu, @"Quit tmpltr", @selector(terminate:), @"q");

  /* an upper case key is with Shift */
  menu = addMenu(bar, @"File");
  addItem(menu, @"Open Logs…", @selector(openLogs:), @"o");
  addItem(menu, @"Add Logs…", @selector(addLogs:), @"O");
  [menu addItem:NSMenuItem.separatorItem];
  addItem(menu, @"Load Ignore List…", @selector(loadIgnore:), @"l");
  addItem(menu, @"Save Ignore List", @selector(saveIgnore:), @"s");
  addItem(menu, @"Save Ignore List As…", @selector(saveIgnoreAs:), @"S");
  [menu addItem:NSMenuItem.separatorItem];
  types = addMenu(menu, @"Export the Templates Shown");
  addItem(types, @"Text, Same as the tmpltr Command…", @selector(exportView:), @"e").tag = EXPORT_TEXT;
  addItem(types, @"Templates Only, for -t and -M…", @selector(exportView:), @"").tag = EXPORT_TEMPLATES;
  addItem(types, @"CSV…", @selector(exportView:), @"").tag = EXPORT_CSV;
  [menu addItem:NSMenuItem.separatorItem];
  addItem(menu, @"Close", @selector(performClose:), @"w");

  menu = addMenu(bar, @"Edit");
  addItem(menu, @"Undo", @selector(undoStep:), @"z");
  addItem(menu, @"Redo", @selector(redoStep:), @"Z");
  [menu addItem:NSMenuItem.separatorItem];
  addItem(menu, @"Cut", @selector(cut:), @"x");
  addItem(menu, @"Copy", @selector(copy:), @"c");
  addItem(menu, @"Paste", @selector(paste:), @"v");
  addItem(menu, @"Select All", @selector(selectAll:), @"a");
  [menu addItem:NSMenuItem.separatorItem];
  addItem(menu, @"Filter", @selector(find:), @"f");

  menu = addMenu(bar, @"Templates");
  addItem(menu, @"Run", @selector(run:), @"r");
  addItem(menu, @"Stop", @selector(stop:), @".");
  [menu addItem:NSMenuItem.separatorItem];
  addItem(menu, @"Cluster: Show Fields That Do Not Change", @selector(toggleCluster:), @"");
  addItem(menu, @"Greedy: Ignore Quotes", @selector(toggleGreedy:), @"");
  [menu addItem:NSMenuItem.separatorItem];
  addItem(menu, @"Show Matching Lines", @selector(showLines:), @"\r");
  addItem(menu, @"Ignore", @selector(ignoreSelected:), delete);
  addItem(menu, @"Clear Ignore List", @selector(clearIgnore:), @"");

  menu = addMenu(bar, @"Window");
  addItem(menu, @"Minimize", @selector(performMiniaturize:), @"m");
  addItem(menu, @"Zoom", @selector(performZoom:), @"");
  NSApp.windowsMenu = menu;

  menu = addMenu(bar, @"Help");
  addItem(menu, @"Field Types", @selector(showFields:), help).keyEquivalentModifierMask = 0;
  NSApp.helpMenu = menu;
  NSApp.mainMenu = bar;
}

- (NSMenu *)listMenu
{
  NSMenu *menu = [[NSMenu alloc] init];

  addItem(menu, @"Show Matching Lines", @selector(showLines:), @"");
  addItem(menu, @"Copy", @selector(copy:), @"");
  [menu addItem:NSMenuItem.separatorItem];
  addItem(menu, @"Ignore", @selector(ignoreSelected:), @"");
  return menu;
}

/****
 *
 * main window
 *
 ****/

- (NSArray<NSToolbarItemIdentifier> *)toolbarDefaultItemIdentifiers:(NSToolbar *)toolbar
{
  (void)toolbar;
  return @[ @"open", @"run", NSToolbarFlexibleSpaceItemIdentifier, @"options", @"filter" ];
}

- (NSArray<NSToolbarItemIdentifier> *)toolbarAllowedItemIdentifiers:(NSToolbar *)toolbar
{
  return [self toolbarDefaultItemIdentifiers:toolbar];
}

- (NSToolbarItem *)toolbar:(NSToolbar *)toolbar itemForItemIdentifier:(NSToolbarItemIdentifier)name
 willBeInsertedIntoToolbar:(BOOL)inserted
{
  NSToolbarItem *item;

  (void)toolbar;
  (void)inserted;
  if ([name isEqualToString:@"filter"])
  {
    NSSearchToolbarItem *search = [[NSSearchToolbarItem alloc] initWithItemIdentifier:name];

    search.searchField = _filter;
    search.preferredWidthForSearchField = 300;
    search.label = @"Filter";
    return search;
  }
  item = [[NSToolbarItem alloc] initWithItemIdentifier:name];
  if ([name isEqualToString:@"options"])
  {
    NSStackView *options = [NSStackView stackViewWithViews:@[ _cluster, _greedy ]];

    options.spacing = 14;
    options.edgeInsets = NSEdgeInsetsMake(0, 10, 0, 10);
    item.view = options;
    item.label = @"Options";
    return item;
  }
  item.view = [name isEqualToString:@"open"] ? _open : _run;
  item.label = ((NSButton *)item.view).title;
  return item;
}

- (void)createToolbar
{
  NSToolbar *toolbar = [[NSToolbar alloc] initWithIdentifier:@"main"];

  _open = [NSButton buttonWithTitle:@"Open…" target:self action:@selector(openLogs:)];
  _run = [NSButton buttonWithTitle:@"Run" target:self action:@selector(run:)];
  _cluster = [NSButton checkboxWithTitle:@"Cluster" target:self action:@selector(toggleCluster:)];
  _cluster.toolTip = @"Show the fields that do not change";
  _greedy = [NSButton checkboxWithTitle:@"Greedy" target:self action:@selector(toggleGreedy:)];
  _greedy.toolTip = @"Ignore quotes";
  _filter = [[NSSearchField alloc] init];
  _filter.placeholderString = @"Text in the template or in the first line";
  _filter.accessibilityLabel = @"Filter";
  _filter.delegate = self;
  _filter.target = self;
  _filter.action = @selector(filterChanged:);

  toolbar.delegate = self;
  toolbar.displayMode = NSToolbarDisplayModeIconOnly;
  toolbar.allowsUserCustomization = NO;
  _window.toolbar = toolbar;
}

static NSScrollView *scrolled(NSView *view)
{
  NSScrollView *scroll = [[NSScrollView alloc] init];

  scroll.documentView = view;
  scroll.hasVerticalScroller = YES;
  scroll.hasHorizontalScroller = YES;
  scroll.autohidesScrollers = YES;
  return scroll;
}

- (ListView *)newList:(NSString *)label
{
  ListView *list = [[ListView alloc] init];

  list.owner = self;
  list.dataSource = self;
  list.delegate = self;
  list.rowHeight = ROW_HEIGHT;
  list.allowsMultipleSelection = YES;
  list.allowsColumnReordering = NO;
  list.accessibilityLabel = label;
  return list;
}

- (void)addColumn:(int)index title:(NSString *)title width:(double)width
{
  NSTableColumn *column = [[NSTableColumn alloc] initWithIdentifier:@(index).stringValue];

  column.title = title;
  column.width = width;
  column.minWidth = 60;
  column.sortDescriptorPrototype = [NSSortDescriptor sortDescriptorWithKey:column.identifier ascending:YES];
  [_list addTableColumn:column];
}

/* A list, and the text in the middle of it when it is empty. The text is not in
   the scroll view, because that puts its own views on top. */
static NSView *withPlaceholder(NSScrollView *scroll, NSTextField *label)
{
  NSView *view = [[NSView alloc] init];

  label.textColor = NSColor.secondaryLabelColor;
  label.drawsBackground = YES;
  label.backgroundColor = NSColor.controlBackgroundColor;
  for (NSView *part in @[ scroll, label ])
  {
    part.translatesAutoresizingMaskIntoConstraints = NO;
    [view addSubview:part];
  }
  [NSLayoutConstraint activateConstraints:@[
    [scroll.topAnchor constraintEqualToAnchor:view.topAnchor],
    [scroll.bottomAnchor constraintEqualToAnchor:view.bottomAnchor],
    [scroll.leadingAnchor constraintEqualToAnchor:view.leadingAnchor],
    [scroll.trailingAnchor constraintEqualToAnchor:view.trailingAnchor],
    [label.centerXAnchor constraintEqualToAnchor:view.centerXAnchor],
    [label.centerYAnchor constraintEqualToAnchor:view.centerYAnchor]
  ]];
  return view;
}

- (NSView *)newTemplates
{
  _list = [self newList:@"Templates"];
  _list.menu = [self listMenu];
  _list.target = self;
  _list.doubleAction = @selector(onDoubleClick:);
  _list.columnAutoresizingStyle = NSTableViewLastColumnOnlyAutoresizingStyle;
  [self addColumn:SORT_COUNT title:@"Lines" width:90];
  [self addColumn:SORT_TEMPLATE title:@"Template" width:540];
  [self addColumn:SORT_SAMPLE title:@"First line" width:500];
  _list.sortDescriptors = @[ _list.tableColumns[SORT_COUNT].sortDescriptorPrototype ];
  _placeholder = [NSTextField labelWithString:@""];
  return withPlaceholder(scrolled(_list), _placeholder);
}

- (NSView *)newTabs
{
  NSScrollView *details = [NSTextView scrollableTextView];
  NSTabViewItem *item = [[NSTabViewItem alloc] initWithIdentifier:@"details"];
  NSTableColumn *column = [[NSTableColumn alloc] initWithIdentifier:@"line"];

  _details = details.documentView;
  _details.editable = NO;
  _details.richText = NO;
  _details.textContainerInset = NSMakeSize(8, 8);
  _details.accessibilityLabel = @"Details";
  item.label = @"Details";
  item.view = details;

  _lineList = [self newList:@"Matching lines"];
  _lineList.headerView = nil;
  _lineList.columnAutoresizingStyle = NSTableViewNoColumnAutoresizing;
  [_lineList addTableColumn:column];
  _linesPlaceholder = [NSTextField labelWithString:@"Select a template and press Return to find its lines."];
  _linesTab = [[NSTabViewItem alloc] initWithIdentifier:@"lines"];
  _linesTab.label = @"Matching lines";
  _linesTab.view = withPlaceholder(scrolled(_lineList), _linesPlaceholder);

  _tabs = [[NSTabView alloc] init];
  [_tabs addTabViewItem:item];
  [_tabs addTabViewItem:_linesTab];
  return _tabs;
}

- (void)createWindow
{
  DropView *content = [[DropView alloc] init];
  NSSplitView *split = [[NSSplitView alloc] init];
  NSView *top, *bottom;
  NSLayoutGuide *safeArea;

  _window = [[MainWindow alloc] initWithContentRect:NSMakeRect(0, 0, 1200, 760)
                                          styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                                    NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                                            backing:NSBackingStoreBuffered
                                              defer:YES];
  _window.owner = self;
  _window.releasedWhenClosed = NO;
  _window.restorable = NO;
  _window.tabbingMode = NSWindowTabbingModeDisallowed;
  _window.delegate = self;
  [self createToolbar];

  top = [self newTemplates];
  bottom = [self newTabs];
  split.vertical = NO;
  split.dividerStyle = NSSplitViewDividerStyleThin;
  [split addArrangedSubview:top];
  [split addArrangedSubview:bottom];
  /* a larger window gives its space to the templates */
  [split setHoldingPriority:NSLayoutPriorityDefaultLow + 1 forSubviewAtIndex:1];

  _status = [NSTextField labelWithString:@""];
  _status.font = [NSFont monospacedDigitSystemFontOfSize:NSFont.smallSystemFontSize weight:NSFontWeightRegular];
  _status.lineBreakMode = NSLineBreakByTruncatingTail;
  [_status setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow
                                    forOrientation:NSLayoutConstraintOrientationHorizontal];
  _progress = [[NSProgressIndicator alloc] init];
  _progress.indeterminate = NO;
  _progress.maxValue = 1;
  _progress.controlSize = NSControlSizeSmall;
  _progress.accessibilityLabel = @"Progress";

  content.owner = self;
  for (NSView *view in @[ split, _status, _progress ])
  {
    view.translatesAutoresizingMaskIntoConstraints = NO;
    [content addSubview:view];
  }
  safeArea = content.safeAreaLayoutGuide;
  [NSLayoutConstraint activateConstraints:@[
    [split.topAnchor constraintEqualToAnchor:safeArea.topAnchor],
    [split.leadingAnchor constraintEqualToAnchor:content.leadingAnchor],
    [split.trailingAnchor constraintEqualToAnchor:content.trailingAnchor],
    [top.heightAnchor constraintGreaterThanOrEqualToConstant:120],
    [bottom.heightAnchor constraintGreaterThanOrEqualToConstant:140],
    [_status.topAnchor constraintEqualToAnchor:split.bottomAnchor constant:6],
    [_status.bottomAnchor constraintEqualToAnchor:content.bottomAnchor constant:-8],
    [_status.leadingAnchor constraintEqualToAnchor:content.leadingAnchor constant:14],
    [_status.trailingAnchor constraintLessThanOrEqualToAnchor:_progress.leadingAnchor constant:-12],
    [_progress.centerYAnchor constraintEqualToAnchor:_status.centerYAnchor],
    [_progress.widthAnchor constraintEqualToConstant:180],
    [_progress.trailingAnchor constraintEqualToAnchor:content.trailingAnchor constant:-14]
  ]];
  _window.contentView = content;
  _window.contentMinSize = NSMakeSize(720, 420);
  [_window setContentSize:NSMakeSize(1200, 760)];
  [content registerForDraggedTypes:@[ NSPasteboardTypeFileURL ]];
  [content layoutSubtreeIfNeeded];
  [split setPosition:NSHeight(split.frame) * 0.6 ofDividerAtIndex:0];

  [self showTitle];
  [self refreshView];
  [_window center];
  [_window makeFirstResponder:_list];
  [_window makeKeyAndOrderFront:nil];
}

/* before application:openURLs: */
- (void)applicationWillFinishLaunching:(NSNotification *)notification
{
  (void)notification;
  NSWindow.allowsAutomaticWindowTabbing = NO;
  [self createMenus];
  [self createWindow];
}

/* a start from a terminal does not put the window in front */
- (void)applicationDidFinishLaunching:(NSNotification *)notification
{
  (void)notification;
  if (@available(macOS 14.0, *))
    [NSApp activate];
  else
    [NSApp activateIgnoringOtherApps:YES];
  [self openArguments];
}

/* files on the command line, main() told AppKit not to use them */
- (void)openArguments
{
  NSArray<NSString *> *arguments = NSProcessInfo.processInfo.arguments;
  NSUInteger i;

  for (i = 1; i < arguments.count; i++)
    if (arguments[i].length > 0 && ![arguments[i] hasPrefix:@"-"])
      [_pending addObject:[NSURL fileURLWithPath:arguments[i]]];
  [self openPending];
}

- (BOOL)applicationSupportsSecureRestorableState:(NSApplication *)application
{
  (void)application;
  return YES;
}

@end

/****
 *
 * main function
 *
 ****/

int main(void)
{
  @autoreleasepool
  {
    /* the application does not keep its delegate */
    static Controller *controller;

    [NSUserDefaults.standardUserDefaults registerDefaults:@{ @"NSTreatUnknownArgumentsAsOpen" : @"NO" }];
    controller = [[Controller alloc] init];
    [NSApplication sharedApplication];
    NSApp.activationPolicy = NSApplicationActivationPolicyRegular;
    NSApp.delegate = controller;
    [NSApp run];
  }
  return 0;
}
