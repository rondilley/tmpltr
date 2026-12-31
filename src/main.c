/*****
 *
 * Description: Main Functions
 * 
 * Copyright (c) 2008-2025, Ron Dilley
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
 * includes
 *.
 ****/

#include "main.h"

/****
 *
 * local variables
 *
 ****/

/****
 *
 * global variables
 *
 ****/

PUBLIC volatile sig_atomic_t reload = FALSE;
PUBLIC Config_t *config = NULL;

/****
 *
 * external variables
 *
 ****/


/****
 * secure integer parsing with validation
 ****/
PRIVATE int safe_parse_int(const char *str, int min_val, int max_val, int *result)
{
  char *endptr;
  long val;
  
  if (!str || !result) {
    return FALSE;
  }
  
  errno = 0;
  val = strtol(str, &endptr, 10);
  
  /* Check for conversion errors */
  if (errno == ERANGE || errno == EINVAL) {
    return FALSE;
  }
  
  /* Check if entire string was consumed */
  if (endptr == str || *endptr != '\0') {
    return FALSE;
  }
  
  /* Check bounds */
  if (val < min_val || val > max_val) {
    return FALSE;
  }
  
  *result = (int)val;
  return TRUE;
}

/****
 * validate file path for security
 ****/
PRIVATE int validate_file_path(const char *path)
{
  char *resolved_path;
  
  if (!path) {
    return FALSE;
  }
  
  /* Check path length */
  if (strlen(path) >= PATH_MAX) {
    fprintf(stderr, "ERR - Path too long: %s\n", path);
    return FALSE;
  }
  
  /* Allow stdin */
  if (strcmp(path, "-") == 0) {
    return TRUE;
  }
  
  /* Resolve the path to detect traversal attempts */
  resolved_path = realpath(path, NULL);
  if (resolved_path == NULL) {
    /* If realpath fails, the file might not exist yet, which is okay for some operations */
    /* But we still need to check for obvious traversal patterns */
    if (strstr(path, "../") != NULL && strstr(path, "../") != path) {
      /* Allow relative paths that start with ../ but reject embedded ../ */
      const char *ptr = path;
      while (strncmp(ptr, "../", 3) == 0) {
        ptr += 3;
      }
      if (strstr(ptr, "../") != NULL) {
        fprintf(stderr, "ERR - Path traversal detected in: %s\n", path);
        return FALSE;
      }
    }
    return TRUE;  /* Allow non-existent files for write operations */
  }
  
  /* Check for absolute paths to sensitive directories */
  if (strncmp(resolved_path, "/etc/", 5) == 0 ||
      strncmp(resolved_path, "/proc/", 6) == 0 ||
      strncmp(resolved_path, "/sys/", 5) == 0 ||
      strncmp(resolved_path, "/dev/", 5) == 0 ||
      strncmp(resolved_path, "/root/", 6) == 0) {
    fprintf(stderr, "ERR - Access to system directory denied: %s\n", resolved_path);
    free(resolved_path);
    return FALSE;
  }
  
  free(resolved_path);
  return TRUE;
}

/****
 * secure file open with symlink protection
 ****/
PRIVATE FILE *secure_fopen(const char *path, const char *mode)
{
  int flags = 0;
  int fd;
  FILE *fp;
  
  if (!path || !mode) {
    return NULL;
  }
  
  /* Determine flags based on mode */
  if (strchr(mode, 'r') && !strchr(mode, '+')) {
    flags = O_RDONLY | O_NOFOLLOW;
  } else if (strchr(mode, 'w')) {
    flags = O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW;
  } else if (strchr(mode, 'a')) {
    flags = O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW;
  } else if (strchr(mode, '+')) {
    if (strchr(mode, 'r')) {
      flags = O_RDWR | O_NOFOLLOW;
    } else if (strchr(mode, 'w')) {
      flags = O_RDWR | O_CREAT | O_TRUNC | O_NOFOLLOW;
    } else if (strchr(mode, 'a')) {
      flags = O_RDWR | O_CREAT | O_APPEND | O_NOFOLLOW;
    }
  } else {
    fprintf(stderr, "ERR - Invalid file mode: %s\n", mode);
    return NULL;
  }
  
  /* Open file with O_NOFOLLOW to prevent symlink attacks */
  fd = open(path, flags, S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
  if (fd == -1) {
    if (errno == ELOOP) {
      fprintf(stderr, "ERR - Symbolic link detected, access denied: %s\n", path);
    }
    return NULL;
  }
  
  /* Convert file descriptor to FILE* */
  fp = fdopen(fd, mode);
  if (fp == NULL) {
    close(fd);
    return NULL;
  }
  
  return fp;
}

/****
 *
 * library callbacks
 *
 ****/

/****
 *
 * Log data comes from anybody, and control characters in it can change what a
 * terminal shows or does. Write them as \xNN, and also bytes that are not UTF-8,
 * because some terminals use 0x80 to 0x9f as control characters. Tabs stay.
 *
 ****/

/* length of the character at s, 0 if it is not safe to show */
PRIVATE size_t safe_char(const unsigned char *s, size_t len)
{
  size_t size, i;

  if (s[0] < 0x80)
    return (s[0] >= ' ' && s[0] != 0x7f) || s[0] == '\t';

  if (s[0] >= 0xc2 && s[0] <= 0xdf)
    size = 2;
  else if (s[0] >= 0xe0 && s[0] <= 0xef)
    size = 3;
  else if (s[0] >= 0xf0 && s[0] <= 0xf4)
    size = 4;
  else
    return 0;
  if (len < size)
    return 0;
  for (i = 1; i < size; i++)
    if ((s[i] & 0xc0) != 0x80)
      return 0;
  /* control characters U+0080 to U+009F, then values with too many bytes,
     surrogates, and values that are too large */
  if ((s[0] == 0xc2 && s[1] < 0xa0) || (s[0] == 0xe0 && s[1] < 0xa0) ||
      (s[0] == 0xed && s[1] > 0x9f) || (s[0] == 0xf0 && s[1] < 0x90) ||
      (s[0] == 0xf4 && s[1] > 0x8f))
    return 0;
  return size;
}

PRIVATE void write_safe(FILE *out, const char *text, size_t len)
{
  const unsigned char *s = (const unsigned char *)text;
  size_t start = 0, pos = 0, size;

  while (pos < len)
  {
    if ((size = safe_char(s + pos, len - pos)) > 0)
    {
      pos += size;
      continue;
    }
    fwrite(s + start, 1, pos - start, out);
    fprintf(out, "\\x%02x", s[pos]);
    start = ++pos;
  }
  fwrite(s + start, 1, len - start, out);
}

/* names of files can also have control characters */
PRIVATE void show_error(const char *name, const char *message)
{
  fputs("ERR - ", stderr);
  if (name != NULL)
  {
    write_safe(stderr, name, strlen(name));
    fputs(": ", stderr);
  }
  write_safe(stderr, message, strlen(message));
  fputc('\n', stderr);
}

PRIVATE void show_message(int level, const char *message, void *user __attribute__((unused)))
{
  if (level == TMPLTR_LOG_ERROR)
    show_error(NULL, message);
  else if (level == TMPLTR_LOG_INFO)
  {
    write_safe(stderr, message, strlen(message));
    fputc('\n', stderr);
  }
  else
  {
    /* these have their own line endings */
    const char *end;

    for (; (end = strchr(message, '\n')) != NULL; message = end + 1)
    {
      write_safe(stdout, message, (size_t)(end - message));
      putchar('\n');
    }
    write_safe(stdout, message, strlen(message));
  }
}

PRIVATE void show_match(const char *line, size_t len, void *user __attribute__((unused)))
{
  /* other programs must get the line as it is */
  if (config->safe_lines)
    write_safe(stdout, line, len);
  else
    fwrite(line, 1, len, stdout);
  putchar('\n');
}

/* user is the line count at the last report */
PRIVATE int show_progress(uint64_t lines, uint64_t bytes __attribute__((unused)), void *user)
{
  uint64_t *reported = (uint64_t *)user;

  if (reload)
  {
    fprintf(stderr, "Processed %lu lines/min\n", (unsigned long)(lines - *reported));
    *reported = lines;
    reload = FALSE;
  }
  return FALSE;
}

/* the file of -w also gets the templates from -t, so that it has all of them */
PRIVATE int save_ignored(const tmpltr_template_t *record, void *user __attribute__((unused)))
{
  /* from an empty line in the file of -t */
  if (record->pattern[0] != '\0')
    fprintf(config->outFile_st, "%s\n", record->pattern);
  return FALSE;
}

PRIVATE int show_template(const tmpltr_template_t *record, void *user __attribute__((unused)))
{
  const char *pattern;

  /* save template if -w was used */
  if (config->outFile_st != NULL)
    fprintf(config->outFile_st, "%s\n", record->pattern);

  if (config->no_output)
    return FALSE;

  pattern = record->clustered != NULL ? record->clustered : record->pattern;
  printf("%12lu ", (unsigned long)record->count);
  write_safe(stdout, pattern, strlen(pattern));
  if (record->clustered == NULL || record->count > 1)
  {
    fputs("||", stdout);
    write_safe(stdout, record->sample, strlen(record->sample));
  }
  putchar('\n');

  return FALSE;
}

/****
 *
 * main function
 *
 ****/

int main(int argc, char *argv[])
{
  PRIVATE int c = 0;
  tmpltr_t *ctx;
  uint64_t reported = 0;
  const char *outPath = NULL;
  int number;
  int status = EXIT_SUCCESS;

#ifndef DEBUG
  struct rlimit rlim;

  rlim.rlim_cur = rlim.rlim_max = 0;
  setrlimit(RLIMIT_CORE, &rlim);
#endif

  /* setup config */
  if ((config = (Config_t *)calloc(1, sizeof(Config_t))) == NULL || (ctx = tmpltr_new()) == NULL)
  {
    fprintf(stderr, "ERR - Out of memory\n");
    return (EXIT_FAILURE);
  }
  tmpltr_set_log_callback(ctx, show_message, NULL);
  tmpltr_set_match_callback(ctx, show_match, NULL);
  tmpltr_set_progress_callback(ctx, show_progress, 1, &reported);

  /* force mode to forground */
  config->mode = MODE_INTERACTIVE;

  /* store current pid */
  config->cur_pid = getpid();

  /* get real uid and gid in prep for priv drop */
  config->gid = getgid();
  config->uid = getuid();

  while (1)
  {
#ifdef HAVE_GETOPT_LONG
    int option_index = 0;
    static struct option long_options[] = {
        {"cluster", no_argument, 0, 'c'},
        {"greedy", no_argument, 0, 'g'},
        {"version", no_argument, 0, 'v'},
        {"debug", required_argument, 0, 'd'},
        {"help", no_argument, 0, 'h'},
        {"cnum", required_argument, 0, 'n'},
        {"templates", required_argument, 0, 't'},
        {"max-templates", required_argument, 0, 'T'},
        {"max-memory", required_argument, 0, 'S'},
        {"write", required_argument, 0, 'w'},
        {"match", required_argument, 0, 'm'},
        {"matchfile", required_argument, 0, 'M'},
        {"line", required_argument, 0, 'l'},
        {"linefile", required_argument, 0, 'L'},
        {"quiet", no_argument, 0, 'q'},
        {"no-output", no_argument, 0, 'q'},
        {0, no_argument, 0, 0}};
    c = getopt_long(argc, argv, "vd:hn:t:T:S:w:cgm:M:l:L:q", long_options, &option_index);
#else
    c = getopt(argc, argv, "vd:hn:t:T:S:w:cgm:M:l:L:q");
#endif

    if (c == -1)
      break;

    switch (c)
    {

    case 'v':
      /* show the version */
      print_version();
      return (EXIT_SUCCESS);

    case 'c':
      /* enable argument clustering */
      tmpltr_set_cluster(ctx, TRUE);
      break;

    case 'd':
      /* show debug info */
      if (!safe_parse_int(optarg, 0, 9, &config->debug)) {
        fprintf(stderr, "ERR - Invalid debug level: %s (must be 0-9)\n", optarg);
        return (EXIT_FAILURE);
      }
      tmpltr_set_debug(ctx, config->debug);
      break;

    case 'g':
      /* ignore quotes */
      tmpltr_set_greedy(ctx, TRUE);
      break;

    case 'n':
      /* override default cluster count */
      if (!safe_parse_int(optarg, 1, TMPLTR_MAX_CLUSTER_DEPTH, &number)) {
        fprintf(stderr, "ERR - Invalid cluster depth: %s (must be 1-%d)\n", optarg, TMPLTR_MAX_CLUSTER_DEPTH);
        return (EXIT_FAILURE);
      }
      tmpltr_set_cluster_depth(ctx, number);
      break;

    case 't':
      /* load template file */
      if (!validate_file_path(optarg)) {
        return (EXIT_FAILURE);
      }
      if (tmpltr_ignore_template_file(ctx, optarg) != TMPLTR_OK)
      {
        fprintf(stderr, "ERR - %s\n", tmpltr_last_error(ctx));
        fprintf(stderr, "ERR - Problem while loading template file\n");
        return (EXIT_FAILURE);
      }
      break;

    case 'T':
      /* limit the number of templates */
      if (!safe_parse_int(optarg, 0, INT_MAX, &number)) {
        fprintf(stderr, "ERR - Invalid number of templates: %s (must be 0-%d)\n", optarg, INT_MAX);
        return (EXIT_FAILURE);
      }
      tmpltr_set_max_templates(ctx, (uint64_t)number);
      break;

    case 'S':
      /* limit the memory for templates, in MB */
      if (!safe_parse_int(optarg, 0, INT_MAX, &number)) {
        fprintf(stderr, "ERR - Invalid memory size: %s (must be 0-%d)\n", optarg, INT_MAX);
        return (EXIT_FAILURE);
      }
      tmpltr_set_max_memory(ctx, (uint64_t)number * 1024 * 1024);
      break;

    case 'h':
      /* show help info */
      print_help();
      return (EXIT_SUCCESS);

    case 'w':
      /* save templates to file */
      if (!validate_file_path(optarg)) {
        return (EXIT_FAILURE);
      }
      outPath = optarg;
      break;

    case 'M':
      /* load match templates from file */
      if (!validate_file_path(optarg)) {
        return (EXIT_FAILURE);
      }
      if (tmpltr_match_template_file(ctx, optarg) != TMPLTR_OK)
      {
        fprintf(stderr, "ERR - %s\n", tmpltr_last_error(ctx));
        fprintf(stderr, "ERR - Problem while loading match template file\n");
        return (EXIT_FAILURE);
      }
      config->match = TRUE;
      break;

    case 'm':
      /* add template to match list */
      if (tmpltr_match_template(ctx, optarg) != TMPLTR_OK)
      {
        fprintf(stderr, "ERR - %s\n", tmpltr_last_error(ctx));
        fprintf(stderr, "ERR - Unable to add match template\n");
        return (EXIT_FAILURE);
      }
      config->match = TRUE;
      break;

    case 'L':
      /* load match lines from file and convert to templates */
      if (!validate_file_path(optarg)) {
        return (EXIT_FAILURE);
      }
      if (tmpltr_match_line_file(ctx, optarg) != TMPLTR_OK)
      {
        fprintf(stderr, "ERR - %s\n", tmpltr_last_error(ctx));
        fprintf(stderr, "ERR - Problem while loading match line file\n");
        return (EXIT_FAILURE);
      }
      config->match = TRUE;
      break;

    case 'l':
      /* convert match line and add as template */
      if (tmpltr_match_line(ctx, optarg) != TMPLTR_OK)
      {
        fprintf(stderr, "ERR - %s\n", tmpltr_last_error(ctx));
        fprintf(stderr, "ERR - Unable to convert match line to a template\n");
        return (EXIT_FAILURE);
      }
      config->match = TRUE;
      break;

    case 'q':
      /* enable quiet mode - skip printing templates at end */
      config->no_output = TRUE;
      break;

    default:
      /* getopt already showed the problem */
      fprintf(stderr, "ERR - Invalid option, use \"%s -h\" to show the options\n", PACKAGE);
      return (EXIT_FAILURE);
    }
  }

  /* this makes the file empty, so do it only if all options are good */
  if (outPath != NULL && (config->outFile_st = secure_fopen(outPath, "w")) == NULL)
  {
    fprintf(stderr, "ERR - Unable to open template file for write [%s]\n", outPath);
    return (EXIT_FAILURE);
  }

  /* check dirs and files for danger */

  if (time(&config->current_time) == -1)
  {
    display(LOG_ERR, "Unable to get current time");

    /* cleanup buffers */
    cleanup(ctx);
    return (EXIT_FAILURE);
  }

  /* initialize program wide config options */
  if ((config->hostname = (char *)calloc(1, MAXHOSTNAMELEN + 1)) == NULL)
  {
    fprintf(stderr, "ERR - Out of memory\n");
    return (EXIT_FAILURE);
  }

  /* get processor hostname */
  if (gethostname(config->hostname, MAXHOSTNAMELEN) != 0)
  {
    display(LOG_ERR, "Unable to get hostname");
    strcpy(config->hostname, "unknown");
  }

  config->cur_pid = getpid();

  /* setup current time updater */
  signal(SIGALRM, ctime_prog);
  alarm(ALARM_TIMER);

  /*
   * get to work
   */

  config->safe_lines = isatty(STDOUT_FILENO);

  /* process all the files */
  while (optind < argc)
  {
    if (!validate_file_path(argv[optind])) {
      fprintf(stderr, "ERR - Invalid file path: %s\n", argv[optind]);
      cleanup(ctx);
      return (EXIT_FAILURE);
    }
    reported = 0;
    if (strcmp(argv[optind], "-") == 0)
      c = tmpltr_process_fd(ctx, STDIN_FILENO);
    else
      c = tmpltr_process_file(ctx, argv[optind]);
    if (c != TMPLTR_OK)
    {
      /* go on with the other files, but report it at the end */
      show_error(argv[optind], tmpltr_last_error(ctx));
      status = EXIT_FAILURE;
    }
    optind++;
  }

  if (config->match)
  {
    /* XXX should print match metrict */
  }
  else
  {
    if (config->outFile_st != NULL)
      tmpltr_foreach_ignored(ctx, save_ignored, NULL);
    /* print the templates we have found */
    if (!config->no_output || config->outFile_st != NULL)
      tmpltr_foreach(ctx, show_template, NULL);
    if (config->no_output && config->outFile_st == NULL) {
      fprintf(stderr, "Template processing complete. Use without -q to see results.\n");
    }
  }

  /* these lines can be the ones that somebody looks for */
  if (tmpltr_dropped_count(ctx) > 0)
  {
    fprintf(stderr, "ERR - %llu lines have other templates and are not in the result, see options -T and -S\n",
            (unsigned long long)tmpltr_dropped_count(ctx));
    status = EXIT_FAILURE;
  }

  /*
   * finished with the work
   */

  /* an incomplete result must not look like a good one, for example if the
     disk is full */
  if (fflush(stdout) != 0 || ferror(stdout))
  {
    fprintf(stderr, "ERR - Unable to write output\n");
    status = EXIT_FAILURE;
  }
  if (config->outFile_st != NULL)
  {
    if (ferror(config->outFile_st) | (fclose(config->outFile_st) != 0))
    {
      fprintf(stderr, "ERR - Unable to write template file\n");
      status = EXIT_FAILURE;
    }
    config->outFile_st = NULL;
  }

  cleanup(ctx);

  return (status);
}

/*****
 *
 * display version info
 *
 *****/

PRIVATE void print_version(void)
{
  printf("%s v%s [%s - %s]\n", PROGNAME, VERSION, __DATE__, __TIME__);
}

/*****
 *
 * print help info
 *
 *****/

PRIVATE void print_help(void)
{
  print_version();

  fprintf(stderr, "\n");
  fprintf(stderr, "syntax: %s [options] filename [filename ...]\n", PACKAGE);

#ifdef HAVE_GETOPT_LONG
  fprintf(stderr, " -c|--cluster           show invariable fields in output\n");
  fprintf(stderr, " -d|--debug (0-9)       enable debugging info\n");
  fprintf(stderr, " -g|--greedy            ignore quotes\n");
  fprintf(stderr, " -h|--help              this info\n");
  fprintf(stderr, " -l|--line {line}       show all lines that match template of {line}\n");
  fprintf(stderr, " -L|--linefile {fname}  show all the lines that match templates of lines in {fname}\n");
  fprintf(stderr, " -m|--match {template}  show all lines that match {template}\n");
  fprintf(stderr, " -M|--matchfile {fname} show all the lines that match templates in {fname}\n");
  fprintf(stderr, " -n|--cnum {num}        max cluster args [default: %d]\n", TMPLTR_DEFAULT_CLUSTER_DEPTH);
  fprintf(stderr, " -q|--quiet             do not show the templates, -w still saves them\n");
  fprintf(stderr, " -S|--max-memory {MB}   most memory for templates, 0 is no limit [default: %d]\n", TMPLTR_DEFAULT_MAX_MEMORY / 1048576);
  fprintf(stderr, " -t|--templates {file}  load templates to ignore\n");
  fprintf(stderr, " -T|--max-templates {num} most templates to collect, 0 is no limit [default: %d]\n", TMPLTR_DEFAULT_MAX_TEMPLATES);
  fprintf(stderr, " -v|--version           display version information\n");
  fprintf(stderr, " -w|--write {file}      save templates to file\n");
  fprintf(stderr, " filename               one or more files to process, use '-' to read from stdin\n");
#else
  fprintf(stderr, " -c            show invariable fields in output\n");
  fprintf(stderr, " -d {lvl}      enable debugging info\n");
  fprintf(stderr, " -g            ignore quotes\n");
  fprintf(stderr, " -h            this info\n");
  fprintf(stderr, " -l {line}     show all lines that match template of {line}\n");
  fprintf(stderr, " -L {fname}    show all the lines that match templates of lines in {fname}\n");
  fprintf(stderr, " -m {template} show all lines that match {template}\n");
  fprintf(stderr, " -M {fname}    show all the lines that match templates in {fname}\n");
  fprintf(stderr, " -n {num}      max cluster args [default: %d]\n", TMPLTR_DEFAULT_CLUSTER_DEPTH);
  fprintf(stderr, " -q            do not show the templates, -w still saves them\n");
  fprintf(stderr, " -S {MB}       most memory for templates, 0 is no limit [default: %d]\n", TMPLTR_DEFAULT_MAX_MEMORY / 1048576);
  fprintf(stderr, " -t {file}     load templates to ignore\n");
  fprintf(stderr, " -T {num}      most templates to collect, 0 is no limit [default: %d]\n", TMPLTR_DEFAULT_MAX_TEMPLATES);
  fprintf(stderr, " -v            display version information\n");
  fprintf(stderr, " -w {file}     save templates to file\n");
  fprintf(stderr, " filename      one or more files to process, use '-' to read from stdin\n");
#endif

  fprintf(stderr, "\n");
}

/****
 *
 * cleanup
 *
 ****/

PRIVATE void cleanup(tmpltr_t *ctx)
{
  /* the handler uses config */
  alarm(0);
  signal(SIGALRM, SIG_IGN);

  tmpltr_free(ctx);

  if (config->outFile_st != NULL)
    fclose(config->outFile_st);
  free(config->hostname);
  free(config);
  config = NULL;
}

/*****
 *
 * interrupt handler (current time)
 *
 *****/

void ctime_prog(int signo)
{
  /* disable SIGALRM */
  signal(SIGALRM, SIG_IGN);
  /* update current time */

  if (signo != SIGALRM)
  {
    fprintf(stderr, "ERR - ctime_prog called with unexpected signal %d\n", signo);
    return;
  }

  if (time(&config->current_time) == -1)
    fprintf(stderr, "ERR - Unable to update current time\n");
  config->alarm_count++;
  if (config->alarm_count == 60)
  {
    reload = TRUE;
    config->alarm_count = 0;
  }

  /* reset SIGALRM */
  signal(SIGALRM, ctime_prog);
  /* reset alarm */
  alarm(ALARM_TIMER);
}
