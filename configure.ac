dnl Process this file with autoconf to produce a configure script
m4_include([m4/version.m4])
AC_PREREQ([2.59])
AC_INIT([Log Templater], VERSION_NUMBER, [ron.dilley@uberadmin.com], [tmpltr], [http://www.uberadmin.com/Projects/tmpltr/])
AC_CONFIG_SRCDIR(src/main.c)
AC_CONFIG_AUX_DIR(config)
AC_CONFIG_MACRO_DIR([m4])
AC_USE_SYSTEM_EXTENSIONS

AM_INIT_AUTOMAKE

dnl Checks for programs
AC_PROG_CC
dnl only for the GUI on macOS, but automake must always know it
AC_PROG_OBJC
AM_PROG_AR
LT_INIT

dnl make /usr/local as the default install dir
AC_PREFIX_DEFAULT(/usr/local)

CFLAGS="${CFLAGS} -I. -I.. -I../include `getconf LFS64_CFLAGS`"
LDFLAGS="${LDFLAGS} `getconf LFS64_LDFLAGS` `getconf LFS64_LIBS`"

SPLINT="no"
AC_ARG_ENABLE(splint,
    [  --enable-splint         Debug the code with splint],
	SPLINT="yes"      
	CC="splint -D -I"
    ,)

DEBUG="no"
AC_ARG_ENABLE(debug,
    [  --enable-debug          Enable debugging],
    [ if test "$GCC" = yes; then
          DEBUG="yes"
          CFLAGS="${CFLAGS} -DDEBUG -ggdb"
      else
          DEBUG="yes"
          CFLAGS="${CFLAGS} -DDEBUG"
      fi
    ],)

MEM_DEBUG="no"
AC_ARG_ENABLE(memdebug,
    [  --enable-memdebug       Enable memory debugging],
      MEM_DEBUG="yes"
      CFLAGS="${CFLAGS} -DMEM_DEBUG"
    ,)

SHOW_MEM_DEBUG="no"
AC_ARG_ENABLE(showmemdebug,
    [  --enable-showmemdebug   Enable verbose memory debugging],
      SHOW_MEM_DEBUG="yes"
      MEM_DEBUG="yes"
      CFLAGS="${CFLAGS} -DMEM_DEBUG -DSHOW_MEM_DEBUG"
    ,)


PINEAPPLE="no"
AC_ARG_ENABLE(pineapple,
    [  --enable-pineapple      Enable Tom Liston PINEAPPLE mode],
      PINEAPPLE="yes"
      CFLAGS="${CFLAGS} -DPINEAPPLE"
    ,)

HARDENING="no"
PIE_LDFLAGS=""
AC_SUBST([PIE_LDFLAGS])
AC_ARG_ENABLE(hardening,
    [  --enable-hardening      Enable compiler security hardening],
    [ if test "$GCC" = yes; then
          HARDENING="yes"
          CFLAGS="${CFLAGS} -fstack-protector-strong -D_FORTIFY_SOURCE=2 -fPIE"
          CFLAGS="${CFLAGS} -Wformat -Wformat-security -Werror=format-security"
          CFLAGS="${CFLAGS} -fno-strict-overflow -fno-delete-null-pointer-checks"
          LDFLAGS="${LDFLAGS} -Wl,-z,relro -Wl,-z,now"
          # not for the shared library
          PIE_LDFLAGS="-pie"
      fi
    ],)

STATIC_ANALYSIS="no"
AC_ARG_ENABLE(static-analysis,
    [  --enable-static-analysis Enable static analysis tools],
    [
          STATIC_ANALYSIS="yes"
          # Check for static analysis tools
          AC_CHECK_PROG(CLANG_ANALYZER, scan-build, yes, no)
          AC_CHECK_PROG(CPPCHECK, cppcheck, yes, no)
          AC_CHECK_PROG(SPLINT_TOOL, splint, yes, no)
          
          if test "$CLANG_ANALYZER" = "yes"; then
            AC_MSG_NOTICE([Clang Static Analyzer (scan-build) found])
          fi
          
          if test "$CPPCHECK" = "yes"; then
            AC_MSG_NOTICE([cppcheck found])
          fi
          
          if test "$SPLINT_TOOL" = "yes"; then
            AC_MSG_NOTICE([splint found])
          fi
    ],)
    
GPROF="no"
AC_ARG_ENABLE(gprof,
    [  --enable-gprof          Enable profiler],
    [ if test "$GCC" = yes; then
          GPROF="yes"
          CFLAGS="${CFLAGS} -DGPROF -pg"
          # Remove -fomit-frame-pointer when profiling as they conflict
          CFLAGS="${CFLAGS} -fno-omit-frame-pointer"
      else
          GPROF="yes"
          CFLAGS="${CFLAGS} -DGPROF"
      fi
    ],
    [ if test "$GCC" = yes; then
          # Add -fomit-frame-pointer only when gprof is disabled
          CFLAGS="${CFLAGS} -fomit-frame-pointer"
      fi
    ])

dnl ############# Optimization flags

dnl TMPLTR_CHECK_FLAG(VARIABLE, FLAG)
dnl Append FLAG to VARIABLE if the toolchain can compile and link with it.
dnl -Werror is needed because clang only warns about some gcc-specific flags.
dnl The flags before it are also there: clang on macOS refuses -ffat-lto-objects,
dnl but only together with -flto.
AC_DEFUN([TMPLTR_CHECK_FLAG], [
    AC_MSG_CHECKING([whether $CC accepts $2])
    tmpltr_save_CFLAGS="${CFLAGS}"
    CFLAGS="${CFLAGS} -Werror ${$1} $2"
    AC_LINK_IFELSE([AC_LANG_SOURCE([[int main(void) { return 0; }]])],
        [AC_MSG_RESULT([yes])
         $1="${$1} $2"],
        [AC_MSG_RESULT([no])])
    CFLAGS="${tmpltr_save_CFLAGS}"
])

OPT_CFLAGS="-O3"
OPT_LDFLAGS=""
TMPLTR_CHECK_FLAG([OPT_CFLAGS], [-march=native])
TMPLTR_CHECK_FLAG([OPT_CFLAGS], [-mtune=native])
TMPLTR_CHECK_FLAG([OPT_CFLAGS], [-flto])
TMPLTR_CHECK_FLAG([OPT_CFLAGS], [-funroll-loops])
TMPLTR_CHECK_FLAG([OPT_CFLAGS], [-fprefetch-loop-arrays])
TMPLTR_CHECK_FLAG([OPT_CFLAGS], [-finline-functions])
TMPLTR_CHECK_FLAG([OPT_CFLAGS], [-fstrict-aliasing])
TMPLTR_CHECK_FLAG([OPT_CFLAGS], [-falign-functions=32])
TMPLTR_CHECK_FLAG([OPT_CFLAGS], [-falign-loops=32])
TMPLTR_CHECK_FLAG([OPT_CFLAGS], [-fpredictive-commoning])
TMPLTR_CHECK_FLAG([OPT_LDFLAGS], [-flto])
TMPLTR_CHECK_FLAG([OPT_LDFLAGS], [-fuse-linker-plugin])
dnl a static library must also have normal objects, for other compilers
TMPLTR_CHECK_FLAG([OPT_CFLAGS], [-ffat-lto-objects])
AC_SUBST([OPT_CFLAGS])
AC_SUBST([OPT_LDFLAGS])
LIB_CFLAGS=""
TMPLTR_CHECK_FLAG([LIB_CFLAGS], [-fvisibility=hidden])
AC_SUBST([LIB_CFLAGS])

dnl ############# Graphical program

dnl This does not use PKG_CHECK_MODULES, because then ./bootstrap would fail on a
dnl system without pkg-config
GUI_MODULES="libadwaita-1 >= 1.5"
GUI="auto"
MACOS_GUI="no"
AC_ARG_ENABLE(gui,
    [  --enable-gui            Build the GUI, needs GTK 4 and libadwaita, or Xcode on macOS (default: if they are installed)],
    [GUI="$enableval"])
AC_ARG_VAR([PKG_CONFIG], [path to pkg-config])
AC_PATH_TOOL([PKG_CONFIG], [pkg-config])
case "$host_os" in
    darwin*)
        dnl The GUI for macOS is tmpltr.app. It uses AppKit, not GTK.
        if test "$GUI" != "no"; then
            AC_MSG_CHECKING([for AppKit])
            tmpltr_save_LIBS="${LIBS}"
            LIBS="${LIBS} -framework Cocoa"
            AC_LANG_PUSH([Objective C])
            AC_LINK_IFELSE([AC_LANG_PROGRAM([[#import <Cocoa/Cocoa.h>]],
                                            [[@autoreleasepool { [NSSearchToolbarItem class]; }]])],
                [MACOS_GUI="yes"])
            AC_LANG_POP([Objective C])
            LIBS="${tmpltr_save_LIBS}"
            AC_MSG_RESULT([$MACOS_GUI])
            if test "$GUI" = "yes" && test "$MACOS_GUI" = "no"; then
                AC_MSG_ERROR([--enable-gui needs Xcode or its command line tools, with the SDK of macOS 11 or later])
            fi
        fi
        GUI="no"
        ;;
esac
if test "$GUI" != "no"; then
    AC_MSG_CHECKING([for $GUI_MODULES])
    if test -n "$PKG_CONFIG" && $PKG_CONFIG --exists "$GUI_MODULES" 2>/dev/null; then
        GUI_CFLAGS=`$PKG_CONFIG --cflags "$GUI_MODULES"`
        GUI_LIBS=`$PKG_CONFIG --libs "$GUI_MODULES"`
        GUI="yes"
        AC_MSG_RESULT([yes])
    else
        AC_MSG_RESULT([no])
        if test "$GUI" = "yes"; then
            AC_MSG_ERROR([--enable-gui needs pkg-config and the development files of $GUI_MODULES])
        fi
        GUI="no"
    fi
fi
AC_SUBST([GUI_CFLAGS])
AC_SUBST([GUI_LIBS])
AM_CONDITIONAL([BUILD_GUI], [test "$GUI" = "yes"])
AM_CONDITIONAL([BUILD_MACOS_GUI], [test "$MACOS_GUI" = "yes"])

dnl macOS finds programs in /Applications and in ~/Applications
AC_ARG_VAR([APPSDIR], [directory for tmpltr.app on macOS (default: /Applications, or PREFIX/Applications with --prefix)])
if test -z "$APPSDIR"; then
    if test "$prefix" = "NONE" || test "$prefix" = "/usr/local"; then
        APPSDIR="/Applications"
    else
        APPSDIR="${prefix}/Applications"
    fi
fi

dnl ############# System Dependencies

AC_MSG_CHECKING([for special system dependencies])

AC_CANONICAL_HOST
AC_C_CONST

dnl Checks for OS type.
case "$host" in
    *-freebsd*)
        AC_DEFINE([BSD_DERIVED],1,BSD_DERIVED)
        AC_DEFINE([FREEBSD],1,FREEBSD)
	LDFLAGS="${LDFLAGS}"
        ;;
    *-netbsd*)
        AC_DEFINE([BSD_DERIVED],1,BSD_DERIVED)
        AC_DEFINE([NETBSD],1,NETBSD)
        ;;
    *-openbsd*)
        AC_DEFINE([BSD_DERIVED],1,BSD_DERIVED)
        AC_DEFINE([OPENBSD],1,OPENBSD)
	LDFLAGS="${LDFLAGS}"
        ;;
    *-apple*)
        AC_DEFINE([BSD_DERIVED],1,BSD_DERIVED)
        AC_DEFINE([MACOS],1,MACOS)
        LDFLAGS="${LDFLAGS}"
        ;;
    *-linux*)
        AC_DEFINE([SYSV_DERIVED],1,SYSV_DERIVED)
        AC_DEFINE([LINUX],1,LINUX)
        AC_SUBST(more_incl)
        more_incl="-I/usr/include/pcap"
	AC_DEFINE([__USE_BSD],1,__USE_BSD)
	AC_DEFINE([__FAVOR_BSD],1,__FAVOR_BSD)
	LDFLAGS="${LDFLAGS}"
        ;;
    *-solaris2.10)
        AC_DEFINE([SYSV_DERIVED],1,SYSV_DERIVED)
        AC_DEFINE([SOLARIS],1,SOLARIS)
	AC_DEFINE([SOLARIS10],1,SOLARIS10)
	LDFLAGS="${LDFLAGS}"
        ;;
    *-solaris*)
        AC_DEFINE([SYSV_DERIVED],1,SYSV_DERIVED)
        AC_DEFINE([SOLARIS],1,SOLARIS)
	LDFLAGS="${LDFLAGS}"
        ;;
    *-aix*)
        AC_DEFINE([SYSV_DERIVED],1,SYSV_DERIVED)
        AC_DEFINE([AIX],1,AIX)
        ;;
    *-cygwin*|*-msys*)
        AC_DEFINE([CYGWIN],1,CYGWIN)
        ;;
    *-hpux*)
        AC_DEFINE([SYSV_DERIVED],1,SYSV_DERIVED)
        AC_DEFINE([HPUX],1,HPUX)
        ;;
esac

dnl ############## Header Checks
AC_HEADER_DIRENT
AC_CHECK_HEADERS([arpa/inet.h])
AC_CHECK_HEADERS([fcntl.h])
AC_CHECK_HEADERS([netdb.h])
AC_CHECK_HEADERS([netinet/in.h])
AC_CHECK_HEADERS([netinet/ip.h])
AC_CHECK_HEADERS([netinet/udp.h])
AC_CHECK_HEADERS([netinet/tcp.h])
AC_CHECK_HEADERS([netinet/in_systm.h])
AC_CHECK_HEADERS([netinet/if_ether.h])
AC_CHECK_HEADERS([netinet/ether.h])
AC_CHECK_HEADERS([paths.h])
AC_CHECK_HEADERS([signal.h])
AC_CHECK_HEADERS([standards.h])
AC_CHECK_HEADERS([stdint.h])
AC_CHECK_HEADERS([stdlib.h])
AC_CHECK_HEADERS([string.h])
AC_CHECK_HEADERS([strings.h])
AC_CHECK_HEADERS([sys/ioctl.h])
AC_CHECK_HEADERS([sys/param.h])
AC_CHECK_HEADERS([sys/random.h])
AC_CHECK_HEADERS([sys/socket.h])
AC_CHECK_HEADERS([sys/time.h])
AC_CHECK_HEADERS([sys/resource.h])
AC_CHECK_HEADERS([sys/bitypes.h])
AC_CHECK_HEADERS([sys/dir.h])
AC_CHECK_HEADERS([sys/ndir.h])
AC_CHECK_HEADERS([sys/stat.h])
AC_CHECK_HEADERS([sys/types.h])
AC_CHECK_HEADERS([sys/sockio.h])
AC_CHECK_HEADERS([sys/cdefs.h])
AC_CHECK_HEADERS([unistd.h])
AC_CHECK_HEADERS([getopt.h])
AC_CHECK_HEADERS([syslog.h])
AC_CHECK_HEADERS([dirent.h])
AC_CHECK_HEADERS([inttypes.h])
AC_CHECK_HEADERS([linux/if_ether.h])
AC_CHECK_HEADERS([memory.h])
AC_CHECK_HEADERS([ndir.h])
AC_CHECK_HEADERS([netdb.h])
AC_CHECK_HEADERS([net/if.h])
AC_CHECK_HEADERS([unistd.h])
AC_CHECK_HEADERS([vfork.h])
AC_CHECK_HEADERS([libintl.h])
AC_CHECK_HEADERS([wchar.h])

dnl ############## Declaration checks
dnl POSIX leaves declaring environ to the application, only some systems do it
AC_CHECK_DECLS([environ])

dnl ############## Function checks
AC_CHECK_FUNCS([getopt_long])
AC_CHECK_FUNCS([alarm])
AC_CHECK_FUNCS([bzero])
AC_CHECK_FUNCS([endgrent])
AC_CHECK_FUNCS([endpwent])
AC_CHECK_FUNCS([fchdir])
AC_CHECK_FUNCS([getcwd])
AC_CHECK_FUNCS([getentropy])
AC_CHECK_FUNCS([gethostname])
AC_CHECK_FUNCS([inet_ntoa])
AC_CHECK_FUNCS([localtime_r])
AC_CHECK_FUNCS([memmove])
AC_CHECK_FUNCS([memset])
AC_CHECK_FUNCS([socket])
AC_CHECK_FUNCS([strchr])
AC_CHECK_FUNCS([strdup])
AC_CHECK_FUNCS([isblank])
AC_CHECK_FUNCS([fopen64])
AC_CHECK_FUNCS([strerror])
AC_CHECK_FUNCS([strstr])
AC_CHECK_FUNCS([strtol])
AC_CHECK_FUNCS([strncat])
AC_CHECK_FUNCS([strlcat])
AC_CHECK_FUNC(gethostbyname, , AC_CHECK_LIB(nsl, gethostbyname))
AC_CHECK_FUNC(socket, , AC_CHECK_LIB(socket, socket))
AC_FUNC_CLOSEDIR_VOID
AC_FUNC_FORK
AC_FUNC_LSTAT
AC_FUNC_LSTAT_FOLLOWS_SLASHED_SYMLINK
AC_FUNC_MALLOC
AC_FUNC_REALLOC
AC_FUNC_VPRINTF
AC_FUNC_MEMCMP
AC_FUNC_STRNLEN

dnl ############## Type checks

AC_STRUCT_TM
AC_TYPE_PID_T
AC_TYPE_SIZE_T
AC_TYPE_UID_T
AC_C_INLINE
AC_TYPE_INT32_T
AC_TYPE_UINT16_T
AC_TYPE_UINT32_T
AC_TYPE_UINT8_T

AC_CONFIG_HEADERS(include/config.h)
AC_PROG_INSTALL
AC_CONFIG_FILES([Makefile src/Makefile gui/Makefile gui/macos/Info.plist tmpltr.1 libtmpltr.pc])
AC_OUTPUT

BINDIR=`eval echo ${bindir}`; BINDIR=`eval echo ${BINDIR}`;
MANDIR=`eval echo ${mandir}/${mansubdir}`; MANDIR=`eval echo ${MANDIR}`;

echo ""
echo "-----------------------------------------------"
echo "Host type             : ${host}"
echo "Compiler              : ${CC}"
echo "Compiler flags        : ${CFLAGS}"
echo "Linker flags          : ${LDFLAGS}"
echo "Libraries             : ${LIBS}"
echo ""
echo "Binary                : ${BINDIR}"
echo "Manual pages          : ${MANDIR}"
echo ""
echo "Enable debugging      : ${DEBUG}"
echo "Enable mem debugging  : ${MEM_DEBUG}"
echo "Show mem debugging    : ${SHOW_MEM_DEBUG}"
echo "Security hardening    : ${HARDENING}"
echo "Static analysis       : ${STATIC_ANALYSIS}"
echo "Profiling (gprof)     : ${GPROF}"
if test "$MACOS_GUI" = "yes"; then
    echo "GUI (tmpltr.app)      : yes, in ${APPSDIR}"
else
    echo "GUI (tmpltr-gui)      : ${GUI}"
fi
echo "-----------------------------------------------"
echo ""
