#ifndef RESOURCE_H
#define RESOURCE_H

#define IDR_MENU            1

#define IDM_FILE_NEW        101
#define IDM_FILE_OPEN       102
#define IDM_FILE_SAVE       103
#define IDM_FILE_SAVEAS     104
#define IDM_FILE_PRINT      105
#define IDM_FILE_PRINTSETUP 106
#define IDM_FILE_EXIT       107
#define IDM_FILE_PRINTPREVIEW 108
#define IDM_FILE_PRINTSEL   109
#define IDM_FILE_RECENT     110 /* 110..113 — последние файлы */
#define IDM_FILE_RECENTSEP  114

#define IDM_EDIT_UNDO       201
#define IDM_EDIT_CUT        202
#define IDM_EDIT_COPY       203
#define IDM_EDIT_PASTE      204
#define IDM_EDIT_SELECTALL  205
#define IDM_EDIT_REDO       206
#define IDM_EDIT_FIND       207
#define IDM_EDIT_FINDNEXT   208
#define IDM_EDIT_REPLACE    209
#define IDM_EDIT_PASTEPLAIN 210
#define IDM_EDIT_DATE       211

#define IDM_FORMAT_FONT     301
#define IDM_FORMAT_BOLD     302
#define IDM_FORMAT_UNDERLINE 304
#define IDM_FORMAT_PITCH10  305
#define IDM_FORMAT_PITCH12  306
#define IDM_FORMAT_PITCH17  307
#define IDM_FORMAT_DOUBLESTRIKE 308
#define IDM_FORMAT_EXPANDED 309
#define IDM_FORMAT_SUPERSCRIPT 310
#define IDM_FORMAT_SUBSCRIPT 311
#define IDM_PARA_LEFT       312
#define IDM_PARA_CENTER     313
#define IDM_PARA_RIGHT      314
#define IDM_PARA_JUSTIFY    315
#define IDM_PARA_INDENT     316
#define IDM_PARA_OUTDENT    317
#define IDM_FORMAT_PRNFONTS 318

#define IDM_VIEW_TOOLBAR    401
#define IDM_VIEW_STATUSBAR  402
#define IDM_VIEW_WRAPPAGE   403

#define IDM_HELP_ABOUT      501
#define IDM_HELP_CONTENTS   502

#define IDM_JOKE_CRASH      901

#define IDC_EDIT            1001
#define IDC_STATUSBAR       1002
#define IDC_TOOLBAR         1003

#define IDC_RADIO_T14       2001
#define IDC_RADIO_T15       2002
#define IDC_CHK_NOFF        2003
#define IDC_RADIO_MODE_PRINTER 2006
#define IDC_RADIO_MODE_SOFTWARE 2007
#define IDC_EDIT_FEEDLINES  2008
#define IDC_EDIT_COLS       2009
#define IDC_EDIT_LINES      2010
#define IDC_CHK_UNIDIR      2011
#define IDC_EDIT_LINESPACING 2012
#define IDC_EDIT_LEFTMARGIN  2013
#define IDC_STATIC_LINESPACING_MM 2014
#define IDC_CHK_LANDSCAPE   2015
#define IDC_CHK_FILENAME    2016

/* встроенные в exe ресурсы (см. app.rc): иконки тулбара, DLL RichEdit, шрифты, справка */
#define IDI_APP             100
#define IDB_TOOLBAR         9001
#define IDR_RICHED20        9002
#define IDR_RICHED32        9003
#define IDR_FONT10          9004
#define IDR_FONT12          9005
#define IDR_FONT17          9006
#define IDR_FONTW           9007
#define IDR_HELP            9008
#define IDR_HELPCNT         9009
#define IDR_FONTLICENSE     9010
#endif
