/*****
 *
 * Description: Resource numbers of the Windows program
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

#ifndef RESOURCE_DOT_H
#define RESOURCE_DOT_H

#define IDI_APP 1

#define IDR_MENU 100
#define IDR_KEYS 101      /* always */
#define IDR_LIST_KEYS 102 /* only if a list has the focus */
#define IDD_SETTINGS 103

/* menu and buttons, 1 and 2 are IDOK and IDCANCEL */
#define IDM_OPEN 1000
#define IDM_ADD 1001
#define IDM_LOAD_IGNORE 1002
#define IDM_SAVE_IGNORE 1003
#define IDM_SAVE_IGNORE_AS 1004
#define IDM_EXPORT 1005
#define IDM_EXIT 1006
#define IDM_RUN 1010
#define IDM_STOP 1011
#define IDM_CLUSTER 1012
#define IDM_GREEDY 1013
#define IDM_SETTINGS 1014
#define IDM_IGNORE 1020
#define IDM_UNDO_IGNORE 1021
#define IDM_CLEAR_IGNORE 1022
#define IDM_SHOW_LINES 1023
#define IDM_COPY 1024
#define IDM_SELECT_ALL 1025
#define IDM_FIND 1026
#define IDM_FIELDS 1030
#define IDM_ABOUT 1031

/* controls */
#define IDC_LIST 2000
#define IDC_FILTER 2001
#define IDC_TABS 2002
#define IDC_DETAILS 2003
#define IDC_LINES 2004
#define IDC_STATUS 2005
#define IDC_FILTER_LABEL 2006

#define IDC_DEPTH 2100
#define IDC_MAX_TEMPLATES 2101
#define IDC_MAX_MEMORY 2102

#endif /* RESOURCE_DOT_H */
