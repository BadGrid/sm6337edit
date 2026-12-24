/* Проверка редактора на настоящем RichEdit (wine или Windows): подключает main.c целиком, создаёт
   окно редактора и вызывает его функции напрямую. Запуск — tests/run.sh. Консольная программа:
   печатает OK/FAIL по каждой проверке и возвращает число провалов. */
#define WinMain AppWinMain
#include "../src/main.c"
#undef WinMain
#include "../src/preview.c"
#include <stdio.h>

static int g_failed, g_total;

static void Check(BOOL ok, const char *what)
{
    g_total++;
    if (!ok) g_failed++;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}

/* Задание печати в читаемом виде: ESC-команды как <X n>, CR LF как перевод строки. */
/* «Принтер»: всё, что программа записала в LPT1 (run.sh привязывает его к lpt1.out). */
static unsigned char g_printed[65536];
static DWORD g_printedLen;
static int g_sheets, g_boxes, g_repeat; /* g_repeat — сколько раз ответить «этот лист ещё раз» */

static void CaptureSheet(void)
{
    FILE *f = fopen("lpt1.out", "rb");
    size_t n;
    if (!f) return;
    n = fread(g_printed + g_printedLen, 1, sizeof(g_printed) - g_printedLen, f);
    fclose(f);
    if (n) { g_printedLen += (DWORD)n; g_sheets++; }
    f = fopen("lpt1.out", "wb"); /* следующий лист пишется с начала файла */
    if (f) fclose(f);
}

/* Модальные окна («Заменено: N», «по листам?», «смените лист») закрываем по таймеру согласием. */
static VOID CALLBACK CloseBoxes(HWND h, UINT m, UINT_PTR id, DWORD t)
{
    HWND box = FindWindowA("#32770", NULL);
    (void)h; (void)m; (void)id; (void)t;
    if (!box) return;
    {   /* окно не закрылось за пару секунд (например, диалог выбора файла) — отменяем, чтобы тесты не висли */
        static HWND last; static int stuck;
        stuck = (box == last) ? stuck + 1 : 0;
        last = box;
        if (stuck > 20) {
            char t_[128] = "";
            GetWindowTextA(box, t_, sizeof(t_));
            printf("FAIL зависло окно «%s»\n", t_);
            g_failed++;
            PostMessageA(box, WM_COMMAND, IDCANCEL, 0);
            return;
        }
    }
    g_boxes++;
    CaptureSheet();
    {
        char title[128] = "";
        int answer = GetDlgItem(box, IDYES) ? IDYES : IDOK;
        GetWindowTextA(box, title, sizeof(title));
        /* окно между листами: «Да» — следующий; после последнего листа «Да» значило бы повтор */
        if (strstr(title, "следующий лист")) {
            BOOL last = GetDlgItem(box, IDCANCEL) == NULL;
            if (!last) answer = IDYES;
            else if (g_repeat > 0) { g_repeat--; answer = IDYES; } /* повторить последний лист */
            else answer = IDNO;
        }
        PostMessageA(box, WM_COMMAND, answer, 0);
    }
}

static char *Decode(const unsigned char *j, DWORD n)
{
    static char out[65536];
    DWORD i; size_t k = 0;
    for (i = 0; i < n && k < sizeof(out) - 16; i++) {
        unsigned char c = j[i];
        if (c == 0x1B && i + 1 < n) {
            unsigned char op = j[++i];
            int pl = EscParamLen(op);
            if (pl && i + 1 < n) k += (size_t)sprintf(out + k, "<%c%d>", op, j[++i]);
            else k += (size_t)sprintf(out + k, "<%c>", op);
        } else if (c == 13) continue;
        else if (c == 10) out[k++] = '\n';
        else if (c < 32) k += (size_t)sprintf(out + k, "<%02X>", c);
        else out[k++] = (char)c;
    }
    out[k] = 0;
    return out;
}

static void Settings(Sm6337Settings *s)
{
    ZeroMemory(s, sizeof(*s));
    s->codeTable = 15; s->avoidFormFeed = TRUE; s->pageMode = SM_PAGEMODE_SOFTWARE;
    s->cols = 60; s->lines = 70; s->feedLinesAfterPrint = 0;
}

/* Задание печати текущего документа без шапки (ESC @ и выбор таблицы отрезаны). */
static char *Job(const Sm6337Settings *s)
{
    int lines = 0; DWORD len = 0;
    unsigned char *job = BuildPrintJob(s, &lines, &len);
    char *d, *p;
    if (!job) return "";
    d = Decode(job, len);
    HeapFree(GetProcessHeap(), 0, job);
    p = strstr(d, "<R15>");
    return p ? p + 5 : d;
}

static void LoadRtf(HWND hWnd, const char *rtf)
{
    FILE *f = fopen("harness.rtf", "wb");
    fputs(rtf, f);
    fclose(f);
    OpenDocumentPath(hWnd, "harness.rtf");
}

static void Pump(void)
{
    MSG m;
    while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageA(&m); }
}

static void DumpFail(const char *text) { printf("---- got:\n%s\n----\n", text); }

#define RTF_HEAD "{\\rtf1\\ansi\\ansicpg1251\\deff0{\\fonttbl{\\f0\\fmodern\\fcharset204 SM6337 Mono 10;}{\\f1\\fmodern\\fcharset204 SM6337 Mono 12;}}\\pard\\f0\\fs20 "

static void TestStartup(HWND hWnd)
{
    (void)hWnd;
    Check(!SendMessageA(g_hEdit, EM_CANUNDO, 0, 0), "новый документ: отменять нечего");
    Check(!SendMessageA(g_hEdit, EM_GETMODIFY, 0, 0), "новый документ: не помечен изменённым");
    Check((long)SendMessageA(g_hEdit, EM_GETLIMITTEXT, 0, 0) >= 1000000, "лимит текста не меньше миллиона знаков");
    printf("     (лимит текста: %ld)\n", (long)SendMessageA(g_hEdit, EM_GETLIMITTEXT, 0, 0));
}

static void TestLayout(HWND hWnd)
{
    Sm6337Settings s; char *j;
    Settings(&s);

    LoadRtf(hWnd, RTF_HEAD "one\\par two\\par three\\par four\\par \\b five\\b0 \\par six\\par}");
    j = Job(&s);
    Check(strstr(j, "four\n<E>five") != NULL, "жирный в пятом абзаце попадает на пятый абзац (позиции знаков не сползают)");
    if (!strstr(j, "four\n<E>five")) DumpFail(j);

    LoadRtf(hWnd, RTF_HEAD "\\qc center\\par\\pard\\qr right\\par\\pard\\ql left\\par}");
    j = Job(&s);
    Check(strncmp(j, "                           center\n", 34) == 0, "по центру: 27 пробелов перед словом из 6 при ширине 60");
    Check(strstr(j, "\n                                                       right\nleft") != NULL, "по правому краю и обратно по левому");
    if (!strstr(j, "right\nleft")) DumpFail(j);

    LoadRtf(hWnd, RTF_HEAD "\\fi576 first\\line second\\par\\pard\\li576 third\\par}");
    j = Job(&s);
    /* RichEdit 2.0 превращает \line в новый абзац с тем же отступом — на экране так же */
    Check(strstr(j, "    first\n    second\n    third") != NULL, "отступ первой строки и левый отступ (\\line = новый абзац)");
    if (!strstr(j, "    first\n    second\n    third")) DumpFail(j);

    LoadRtf(hWnd, RTF_HEAD "\\tqr\\tx8640 date\\tab num\\par}");
    j = Job(&s);
    Check(strstr(j, "date                                                     num") != NULL, "правый таб из .rtf прижимает номер к 60-й колонке");
    if (!strstr(j, "date     ")) DumpFail(j);

    LoadRtf(hWnd, RTF_HEAD "ab\\tab cd\\par}");
    j = Job(&s);
    Check(strncmp(j, "ab      cd", 10) == 0, "табуляция по умолчанию: до 8-й колонки");
    if (strncmp(j, "ab      cd", 10)) DumpFail(j);

    s.cols = 20;
    LoadRtf(hWnd, RTF_HEAD "alpha beta gamma delta epsilon\\par}");
    j = Job(&s);
    Check(strncmp(j, "alpha beta gamma\ndelta epsilon", 30) == 0, "перенос по словам");
    if (strncmp(j, "alpha beta gamma\ndelta", 22)) DumpFail(j);
}

static void TestJustify(HWND hWnd)
{
    PARAFORMAT pf; Sm6337Settings s; char *j;
    Settings(&s); s.cols = 20;
    LoadRtf(hWnd, RTF_HEAD "\\qj aa bb cc dd ee ff gg hh ii\\par}");
    ZeroMemory(&pf, sizeof(pf)); pf.cbSize = sizeof(pf);
    SendMessageA(g_hEdit, EM_GETPARAFORMAT, 0, (LPARAM)&pf);
    printf("     (выравнивание после \\qj: %d)\n", (int)pf.wAlignment);
    j = Job(&s);
    Check(strncmp(j, "aa bb cc dd ee ff gg\nhh ii", 26) == 0, "по ширине: строка ровно в 20 знаков не растягивается");
    LoadRtf(hWnd, RTF_HEAD "\\qj aaa bbb ccc ddd eee fff ggg\\par}");
    j = Job(&s);
    Check(strncmp(j, "aaa  bbb ccc ddd eee\nfff ggg", 28) == 0, "по ширине: пробелы растянуты, последняя строка — нет");
    if (strncmp(j, "aaa  bbb ccc ddd eee\nfff ggg", 28)) DumpFail(j);
    SendMessageA(g_hEdit, EM_SETSEL, 0, -1);
    ZeroMemory(&pf, sizeof(pf)); pf.cbSize = sizeof(pf);
    pf.dwMask = PFM_ALIGNMENT; pf.wAlignment = PFA_JUSTIFY;
    SendMessageA(g_hEdit, EM_SETPARAFORMAT, 0, (LPARAM)&pf);
    ZeroMemory(&pf, sizeof(pf)); pf.cbSize = sizeof(pf);
    SendMessageA(g_hEdit, EM_GETPARAFORMAT, 0, (LPARAM)&pf);
    printf("     (выравнивание после кнопки «по ширине»: %d)\n", (int)pf.wAlignment);
}

/* Что сохранили, то и открыли: выравнивание, отступы, табы, шаг и начертание переживают .rtf. */
static void TestRoundTrip(HWND hWnd)
{
    static char before[65536];
    Sm6337Settings s; PARAFORMAT pf; char *j;
    Settings(&s);
    LoadRtf(hWnd, RTF_HEAD "\\qc\\b title\\b0\\par\\pard\\tqr\\tx8640\\f1 date\\tab num\\par\\pard\\fi576 body text\\par}");
    SendMessageA(g_hEdit, EM_SETSEL, (WPARAM)-1, 0);
    { CHARRANGE r; r.cpMin = r.cpMax = 0; SendMessageA(g_hEdit, EM_EXSETSEL, 0, (LPARAM)&r);
      ZeroMemory(&pf, sizeof(pf)); pf.cbSize = sizeof(pf); pf.dwMask = PFM_ALIGNMENT; pf.wAlignment = PFA_JUSTIFY;
      r.cpMin = r.cpMax = 16; SendMessageA(g_hEdit, EM_EXSETSEL, 0, (LPARAM)&r);
      SendMessageA(g_hEdit, EM_SETPARAFORMAT, 0, (LPARAM)&pf); }
    strcpy(before, Job(&s));
    strcpy(g_curFile, "round.rtf");
    SendMessageA(g_hEdit, EM_SETMODIFY, TRUE, 0);
    Check(SaveDocument(hWnd, FALSE), "сохранение .rtf");
    SendMessageA(g_hEdit, WM_SETTEXT, 0, (LPARAM)"");
    OpenDocumentPath(hWnd, "round.rtf");
    j = Job(&s);
    Check(strcmp(before, j) == 0, "после сохранения и открытия печать та же");
    if (strcmp(before, j)) { DumpFail(before); DumpFail(j); }
    else printf("     печать:\n%s\n", j);
    { CHARRANGE r; r.cpMin = r.cpMax = 16; SendMessageA(g_hEdit, EM_EXSETSEL, 0, (LPARAM)&r); }
    ZeroMemory(&pf, sizeof(pf)); pf.cbSize = sizeof(pf);
    SendMessageA(g_hEdit, EM_GETPARAFORMAT, 0, (LPARAM)&pf);
    Check(pf.wAlignment == PFA_JUSTIFY, "«по ширине» сохраняется в .rtf");
    printf("     (выравнивание после открытия: %d)\n", (int)pf.wAlignment);
}

static void TestNewAndLimit(HWND hWnd)
{
    PARAFORMAT pf; CHARFORMAT2A cf; char code[64]; int i, n;
    LoadRtf(hWnd, RTF_HEAD "\\qc\\f1\\b centered bold twelve\\par}");
    Check((long)SendMessageA(g_hEdit, EM_GETLIMITTEXT, 0, 0) >= 1000000, "лимит не сбрасывается открытием файла");
    SendMessageA(hWnd, WM_COMMAND, IDM_FILE_NEW, 0);
    Pump();
    ZeroMemory(&pf, sizeof(pf)); pf.cbSize = sizeof(pf);
    SendMessageA(g_hEdit, EM_GETPARAFORMAT, 0, (LPARAM)&pf);
    ZeroMemory(&cf, sizeof(cf)); cf.cbSize = sizeof(cf);
    SendMessageA(g_hEdit, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
    printf("     после «Создать»: выравнивание %d, шрифт %s, жирный %d, изменён %d, отмена %d\n", (int)pf.wAlignment, cf.szFaceName,
           (cf.dwEffects & CFE_BOLD) != 0, (int)SendMessageA(g_hEdit, EM_GETMODIFY, 0, 0), (int)SendMessageA(g_hEdit, EM_CANUNDO, 0, 0));
    Check(pf.wAlignment == PFA_LEFT, "«Создать»: выравнивание по левому краю");
    Check(strcmp(cf.szFaceName, g_faceNormal) == 0 && !(cf.dwEffects & CFE_BOLD), "«Создать»: обычный шрифт 10, не жирный");
    Check(!SendMessageA(g_hEdit, EM_GETMODIFY, 0, 0) && !SendMessageA(g_hEdit, EM_CANUNDO, 0, 0), "«Создать»: не изменён, отменять нечего");

    LoadRtf(hWnd, RTF_HEAD "first\\line second\\par}");
    GetWindowTextA(g_hEdit, code, sizeof(code));
    n = (int)strlen(code);
    printf("     текст после \\line:");
    for (i = 0; i < n; i++) if ((unsigned char)code[i] < 32) printf(" <%02X>", (unsigned char)code[i]); else putchar(code[i]);
    printf("\n");
}

static void TestSelectionPrint(HWND hWnd)
{
    Sm6337Settings s; CHARRANGE r; char *j;
    Settings(&s);
    LoadRtf(hWnd, RTF_HEAD "one\\par two\\par three\\par four\\par}");
    r.cpMin = 4; r.cpMax = 13; /* "two", конец абзаца, "three" */
    SendMessageA(g_hEdit, EM_EXSETSEL, 0, (LPARAM)&r);
    g_selMin = r.cpMin; g_selMax = r.cpMax; g_printSel = TRUE;
    j = Job(&s);
    g_printSel = FALSE;
    Check(strncmp(j, "two\nthree", 9) == 0 && !strstr(j, "one") && !strstr(j, "four"), "печать выделенного: только выделенные абзацы");
    if (strncmp(j, "two\nthree", 9)) DumpFail(j);
}

/* Большой документ: сколько идёт сбор задания и не уезжает ли при этом экран. */
static void TestBigDocument(HWND hWnd)
{
    static char rtf[200000];
    Sm6337Settings s; DWORD t; int i, first0, first1, lines = 0; DWORD len = 0;
    unsigned char *job; CHARRANGE r0, r1; size_t k;
    Settings(&s);
    k = (size_t)sprintf(rtf, "%s", RTF_HEAD);
    for (i = 0; i < 400; i++) k += (size_t)sprintf(rtf + k, "line %03d: the quick brown fox jumps over the lazy dog\\par ", i);
    sprintf(rtf + k, "}");
    LoadRtf(hWnd, rtf);
    r0.cpMin = r0.cpMax = 10; SendMessageA(g_hEdit, EM_EXSETSEL, 0, (LPARAM)&r0);
    SendMessageA(g_hEdit, EM_LINESCROLL, 0, -100000);
    SendMessageA(g_hEdit, EM_LINESCROLL, 0, 200); /* курсор наверху, а смотрим середину документа */
    Pump();
    first0 = (int)SendMessageA(g_hEdit, EM_GETFIRSTVISIBLELINE, 0, 0);
    t = GetTickCount();
    job = BuildPrintJob(&s, &lines, &len);
    t = GetTickCount() - t;
    if (job) HeapFree(GetProcessHeap(), 0, job);
    Pump();
    first1 = (int)SendMessageA(g_hEdit, EM_GETFIRSTVISIBLELINE, 0, 0);
    SendMessageA(g_hEdit, EM_EXGETSEL, 0, (LPARAM)&r1);
    printf("     %d знаков, сбор задания %lu мс, первая видимая строка %d -> %d\n",
           GetWindowTextLengthA(g_hEdit), (unsigned long)t, first0, first1);
    Check(first0 == first1, "сбор задания печати не перематывает документ");
    Check(r1.cpMin == r0.cpMin && r1.cpMax == r0.cpMax, "сбор задания печати не сдвигает курсор");
    Check(t < 3000, "400 строк собираются быстрее трёх секунд");
}

/* Чтение формата кусками (FindRun) должно давать то же, что и по одному знаку, на любом наборе начертаний. */
static void TestRuns(HWND hWnd)
{
    static const DWORD fx[] = { CFE_BOLD, CFE_UNDERLINE, CFE_STRIKEOUT, CFE_SUPERSCRIPT, CFE_SUBSCRIPT };
    static const DWORD fm[] = { CFM_BOLD, CFM_UNDERLINE, CFM_STRIKEOUT, CFM_SUPERSCRIPT, CFM_SUBSCRIPT };
    int round, bad = 0, runs = 0, chars = 0;
    srand(1234);
    for (round = 0; round < 30; round++) {
        char text[161]; int i, len = 40 + rand() % 120, edits = 1 + rand() % 25;
        CHARRANGE r; CHARFORMAT2A cf, one;
        LONG cp, end;
        for (i = 0; i < len; i++) text[i] = (char)('a' + i % 26);
        text[len] = 0;
        SetWindowTextA(g_hEdit, text);
        for (i = 0; i < edits; i++) {
            int kind = rand() % 7;
            r.cpMin = rand() % len; r.cpMax = r.cpMin + 1 + rand() % (i % 3 ? 3 : 40);
            if (r.cpMax > len) r.cpMax = len;
            SendMessageA(g_hEdit, EM_EXSETSEL, 0, (LPARAM)&r);
            ZeroMemory(&cf, sizeof(cf)); cf.cbSize = sizeof(cf);
            if (kind < 5) { cf.dwMask = fm[kind]; cf.dwEffects = (rand() % 3) ? fx[kind] : 0; }
            else if (kind == 5) { cf.dwMask = CFM_FACE; strcpy(cf.szFaceName, (rand() % 2) ? g_faceElite : g_faceCond); }
            else { cf.dwMask = CFM_SIZE; cf.yHeight = (rand() % 2) ? 200 : 280; }
            SendMessageA(g_hEdit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
        }
        for (cp = 0; cp < len; cp = end) {
            LONG k;
            end = FindRun(cp, len, &cf);
            if (end <= cp || end > len) { bad++; break; }
            runs++;
            for (k = cp; k < end; k++) {
                const DWORD all = CFE_BOLD | CFE_UNDERLINE | CFE_STRIKEOUT | CFE_SUPERSCRIPT | CFE_SUBSCRIPT;
                GetRangeFormat(k, k + 1, &one);
                chars++;
                if ((one.dwEffects & all) != (cf.dwEffects & all) || one.yHeight != cf.yHeight || strcmp(one.szFaceName, cf.szFaceName)) bad++;
            }
        }
    }
    printf("     проверено знаков: %d, кусков: %d, расхождений: %d\n", chars, runs, bad);
    Check(bad == 0, "формат кусками совпадает с посимвольным (30 случайных текстов)");
}

/* Команда «Печать» целиком: поток, вопрос «по листам», паузы на смену листа, байты в LPT1. */
static void TestPrinting(HWND hWnd)
{
    static unsigned char whole[65536];
    Sm6337Settings s; unsigned char *job; DWORD len = 0, start; int lines = 0, i;
    g_cols = 40; g_lines = 5; g_leftMargin = 13; g_lineSpacing = 0; g_feedLinesAfterPrint = 2;
    g_pageMode = SM_PAGEMODE_SOFTWARE; g_avoidFormFeed = TRUE; g_printFileName = FALSE; g_codeTable = 15;
    Settings(&s);
    s.cols = 40; s.lines = 5; s.leftMargin = 13; s.feedLinesAfterPrint = 2;
    LoadRtf(hWnd, RTF_HEAD "l1\\par l2\\par l3\\par l4\\par l5\\par l6\\par l7\\par l8\\par l9\\par l10\\par l11\\par l12}");
    job = BuildPrintJob(&s, &lines, &len);
    memcpy(whole, job, len);
    HeapFree(GetProcessHeap(), 0, job);

    g_printedLen = 0; g_sheets = 0; g_boxes = 0;
    { FILE *f = fopen("lpt1.out", "wb"); if (f) fclose(f); }
    SendMessageA(hWnd, WM_COMMAND, IDM_FILE_PRINT, 0);
    start = GetTickCount();
    while ((g_pjob || Sm6337_PrintBusy()) && GetTickCount() - start < 20000) { Pump(); Sleep(10); }
    for (i = 0; i < 30; i++) { Pump(); Sleep(10); }
    CaptureSheet();
    printf("     строк %d, листов %d, окон %d, байт %lu из %lu\n", lines, g_sheets, g_boxes, (unsigned long)g_printedLen, (unsigned long)len);
    Check(g_sheets == 3, "12 строк по 5 на лист печатаются тремя листами");
    Check(g_printedLen == len && !memcmp(g_printed, whole, len), "листы в сумме — ровно то задание, что и подряд");
    Check(!g_pjob && !Sm6337_PrintBusy(), "после последнего листа печать завершена");

    /* первый лист с жирным «залипшим» до конца — печатаем его дважды */
    LoadRtf(hWnd, RTF_HEAD "l1\\par l2\\par\\b l3\\par l4\\par l5\\par l6\\par\\b0 l7}");
    job = BuildPrintJob(&s, &lines, &len);
    memcpy(whole, job, len);
    HeapFree(GetProcessHeap(), 0, job);
    g_printedLen = 0; g_sheets = 0; g_boxes = 0; g_repeat = 1;
    { FILE *f = fopen("lpt1.out", "wb"); if (f) fclose(f); }
    SendMessageA(hWnd, WM_COMMAND, IDM_FILE_PRINT, 0);
    start = GetTickCount();
    while ((g_pjob || Sm6337_PrintBusy()) && GetTickCount() - start < 20000) { Pump(); Sleep(10); }
    for (i = 0; i < 30; i++) { Pump(); Sleep(10); }
    CaptureSheet();
    {
        DWORD first = PageEnd(whole, len, 0, 5), second = len - first;
        const unsigned char *rep = g_printed + len;            /* то, что ушло после обычных двух листов */
        DWORD repLen = g_printedLen > len ? g_printedLen - len : 0;
        printf("     с повтором: отправок %d, байт %lu (задание %lu, первый лист %lu, повтор %lu)\n",
               g_sheets, (unsigned long)g_printedLen, (unsigned long)len, (unsigned long)first, (unsigned long)repLen);
        Check(g_sheets == 3, "«этот лист ещё раз»: три отправки на два листа");
        Check(repLen > second && rep[0] == 0x1B && rep[1] == '@' && !memcmp(rep + repLen - second, whole + first, second),
              "повтор начинается со сброса принтера и кончается тем же вторым листом");
        {
            DWORD k; BOOL boldOn = FALSE;
            for (k = 0; repLen > second && k + 1 < repLen - second; k++) {
                if (rep[k] == 0x1B && rep[k + 1] == 'E') boldOn = TRUE;
                if (rep[k] == 0x1B && rep[k + 1] == 'F') boldOn = FALSE;
                if (rep[k] == 'l' && rep[k - 1] != 0x1B) break; /* текст в повторе перед листом быть не должен */
            }
            Check(boldOn && k + 1 >= repLen - second, "перед повтором включён жирный и нет текста первого листа");
        }
        Check(!g_pjob && !Sm6337_PrintBusy(), "после повтора печать доходит до конца");
    }
}

/* Колонка знака на экране (в знаках шрифта 10 cpi от левого края текста).
   У RichEdit 2.0 (в отличие от 1.0 и 3.0) EM_POSFROMCHAR устроен как у обычного EDIT. */
static double ScreenCol(int cp)
{
    int x0 = (short)LOWORD(SendMessageA(g_hEdit, EM_POSFROMCHAR, 0, 0));
    int x1 = (short)LOWORD(SendMessageA(g_hEdit, EM_POSFROMCHAR, 1, 0));
    int x = (short)LOWORD(SendMessageA(g_hEdit, EM_POSFROMCHAR, cp, 0));
    return (double)(x - x0) / (double)(x1 - x0);
}

/* Табы: где знак стоит на экране, там он должен стоять и на бумаге. */
static void TestTabsMatch(HWND hWnd)
{
    Sm6337Settings s; char *j;
    Settings(&s);
    SendMessageA(hWnd, WM_COMMAND, IDM_FILE_NEW, 0);
    SetWindowTextA(g_hEdit, "abcdefg\tX\r\nabcdefgh\tY\r\n\t\tZ");
    SetTabStops();
    Pump();
    j = Job(&s);
    printf("     экран: X в колонке %.1f, Y в %.1f, Z в %.1f\n", ScreenCol(8), ScreenCol(19), ScreenCol(23));
    Check(strncmp(j, "abcdefg X\nabcdefgh        Y\n                Z", 45) == 0, "печать: стопы через 8 колонок");
    Check((int)(ScreenCol(8) + 0.5) == 8 && (int)(ScreenCol(19) + 0.5) == 16 && (int)(ScreenCol(23) + 0.5) == 16,
          "экран: стопы там же, где на печати");

    /* документ, сохранённый прежней версией со стопами через 1152 твипа, выравнивается по-новому */
    {
        PARAFORMAT pf; int k;
        LoadRtf(hWnd, RTF_HEAD "abcdefg\\tab X\\par}");
        ZeroMemory(&pf, sizeof(pf)); pf.cbSize = sizeof(pf); pf.dwMask = PFM_TABSTOPS; pf.cTabCount = MAX_TAB_STOPS;
        for (k = 0; k < MAX_TAB_STOPS; k++) pf.rgxTabs[k] = 1152 * (k + 1);
        SendMessageA(g_hEdit, EM_SETSEL, 0, -1);
        SendMessageA(g_hEdit, EM_SETPARAFORMAT, 0, (LPARAM)&pf);
        strcpy(g_curFile, "old.rtf");
        SaveDocument(hWnd, FALSE);
        OpenDocumentPath(hWnd, "old.rtf");
    }
    j = Job(&s);
    printf("     после открытия старого документа X в колонке %.1f\n", ScreenCol(8));
    Check((int)(ScreenCol(8) + 0.5) == 8 && strncmp(j, "abcdefg X", 9) == 0, "старые стопы 1152 заменяются на новые");
    /* а чужие стопы остаются как есть */
    LoadRtf(hWnd, RTF_HEAD "\\tx2880 ab\\tab X\\par}");
    j = Job(&s);
    Check(strncmp(j, "ab                  X", 21) == 0, "свой стоп из .rtf не трогаем");
}

/* Знаки, которых нет в ASCII: что уходит на принтер и что показывает предпросмотр. */
static void TestSymbols(HWND hWnd)
{
    Sm6337Settings s; unsigned char *job; DWORD len = 0; int lines = 0, i, t; char shown[128];
    static const int tables[2] = { 15, 14 };
    for (t = 0; t < 2; t++) {
        Settings(&s); s.codeTable = tables[t];
        SendMessageA(hWnd, WM_COMMAND, IDM_FILE_NEW, 0);
        SetWindowTextA(g_hEdit, "\xB9 5 \xB1 1. a-b \x97 \xABq\xBB\x85 36\xB0");
        job = BuildPrintJob(&s, &lines, &len);
        Check(memchr(job, 0xFC, len) && memchr(job, 0xFB, len) && !memchr(job, '?', len) && !memchr(job, '#', len),
              t ? "таблица 14: № и ± своими кодами, без «?» и «#»" : "таблица 15: № и ± своими кодами, без «?» и «#»");
        ParseJob(job, len, &s);
        for (i = 0; i < g_glCount && i < (int)sizeof(shown) - 1; i++) shown[i] = (char)g_gl[i].ch;
        shown[i] = 0;
        Check(strcmp(shown, "\xB9 5 \xB1 1. a-b - \"q\". 36o") == 0, "предпросмотр показывает то, что напечатается");
        if (strcmp(shown, "\xB9 5 \xB1 1. a-b - \"q\". 36o")) DumpFail(shown);
        HeapFree(GetProcessHeap(), 0, job);
        HeapFree(GetProcessHeap(), 0, g_gl); g_gl = NULL; g_glCount = 0;
    }
}

/* «Перенос по ширине листа»: переносы и центр на экране там же, где на печати, при любой ширине окна. */
static void TestPageWidth(HWND hWnd)
{
    Sm6337Settings s; char *j; char buf[256];
    Settings(&s); s.cols = 30; g_cols = 30; g_leftMargin = 0; g_wrapPage = TRUE;
    LoadRtf(hWnd, RTF_HEAD "alpha beta gamma delta epsilon zeta eta theta\\par\\pard\\qc middle\\par}");
    ApplyPageWidth();
    Pump();
    j = Job(&s);
    printf("     печать:\n%s\n", j);
    {
        int line, n = (int)SendMessageA(g_hEdit, EM_GETLINECOUNT, 0, 0);
        printf("     экран (%d строк):\n", n);
        for (line = 0; line < n; line++) {
            int k;
            *(WORD *)buf = sizeof(buf) - 1;
            k = (int)SendMessageA(g_hEdit, EM_GETLINE, line, (LPARAM)buf);
            buf[k] = 0;
            while (k && (buf[k - 1] == '\r' || buf[k - 1] == ' ')) buf[--k] = 0;
            printf("       |%s|\n", buf);
            if (line == 0) Check(strcmp(buf, "alpha beta gamma delta epsilon") == 0, "экран переносит строку там же, где печать (30 знаков)");
        }
    }
    {
        int cp = (int)SendMessageA(g_hEdit, EM_LINEINDEX, 2, 0);
        double col = ScreenCol(cp);
        printf("     «middle» на экране с колонки %.1f\n", col);
        Check(col > 11.0 && col < 13.0, "центр на экране там же, где на печати (12-я колонка)");
    }
    g_wrapPage = FALSE; ApplyPageWidth(); Pump();
    {
        static char longline[600];
        int i, n;
        for (i = 0; i < 100; i++) memcpy(longline + i * 4, "abc ", 4);
        SetWindowTextA(g_hEdit, longline);
        Pump();
        n = (int)SendMessageA(g_hEdit, EM_GETLINECOUNT, 0, 0);
        printf("     400 знаков без переноса по листу: %d строк\n", n);
        Check(n > 1 && (int)SendMessageA(g_hEdit, EM_LINEINDEX, 1, 0) > 40, "без переноса по листу строки переносятся по окну (800 точек)");
    }
    g_wrapPage = TRUE; g_cols = 82; ApplyPageWidth();
}

/* Набор с клавиатуры: по знаку, как WM_CHAR от настоящих клавиш. */
static void Type(const char *t)
{
    while (*t) { SendMessageA(g_hEdit, WM_CHAR, (unsigned char)*t++, 1); Pump(); }
}

static CHARFORMAT2A FormatAt(int cp)
{
    CHARFORMAT2A cf; CHARRANGE keep;
    SendMessageA(g_hEdit, EM_EXGETSEL, 0, (LPARAM)&keep);
    GetRangeFormat(cp, cp + 1, &cf);
    SendMessageA(g_hEdit, EM_EXSETSEL, 0, (LPARAM)&keep); /* проверка не должна менять выделение */
    Pump();
    return cf;
}

/* Поиск по кириллице, «режим набора», сохранение поверх файла, открытие .txt. */
static void TestEveryday(HWND hWnd)
{
    CHARRANGE hit, r; char buf[256]; Sm6337Settings s; char *j; int i;

    SendMessageA(hWnd, WM_COMMAND, IDM_FILE_NEW, 0);
    SetWindowTextA(g_hEdit, "ПРИКАЗ о зачислении. Приказываю. приказ");
    g_findFlags = FR_DOWN; strcpy(g_findBuf, "приказ");
    Check(FindFrom(0, &hit) && hit.cpMin == 0, "поиск по кириллице без учёта регистра находит «ПРИКАЗ»");
    g_findFlags = FR_DOWN | FR_MATCHCASE;
    Check(FindFrom(0, &hit) && hit.cpMin == 33, "с учётом регистра — только строчный");
    g_findFlags = FR_DOWN | FR_WHOLEWORD;
    Check(FindFrom(1, &hit) && hit.cpMin == 33, "слово целиком по кириллице не берёт «Приказываю»");
    g_findFlags = FR_DOWN;

    SendMessageA(hWnd, WM_COMMAND, IDM_FILE_NEW, 0);
    Pump();
    SendMessageA(g_hEdit, EM_EXSETSEL, 0, (LPARAM)&(CHARRANGE){0, 0});
    Type("ab ");
    SendMessageA(hWnd, WM_COMMAND, IDM_FORMAT_BOLD, 0); Pump();
    Type("cd ");
    SendMessageA(hWnd, WM_COMMAND, IDM_FORMAT_BOLD, 0); Pump();
    SendMessageA(hWnd, WM_COMMAND, IDM_FORMAT_PITCH17, 0); Pump();
    Type("ef ");
    SendMessageA(hWnd, WM_COMMAND, IDM_FORMAT_PITCH10, 0); Pump();
    Type("жз");
    GetWindowTextA(g_hEdit, buf, sizeof(buf));
    Check(strcmp(buf, "ab cd ef жз") == 0, "набранный текст на месте, кириллица тоже");
    if (strcmp(buf, "ab cd ef жз")) DumpFail(buf);
    Check(!(FormatAt(0).dwEffects & CFE_BOLD) && (FormatAt(3).dwEffects & CFE_BOLD) && !(FormatAt(6).dwEffects & CFE_BOLD),
          "жирный включается и выключается для нового текста");
    Check(strcmp(FormatAt(6).szFaceName, g_faceCond) == 0 && strcmp(FormatAt(9).szFaceName, g_faceNormal) == 0 &&
          strcmp(FormatAt(10).szFaceName, g_faceNormal) == 0, "шаг 17 и обратно 10; кириллица не меняет шрифт сама");
    Check(SendMessageA(g_hEdit, EM_GETMODIFY, 0, 0) != 0, "после набора документ помечен изменённым");

    /* режим набора держится, когда курсор уходит в другое место */
    SendMessageA(hWnd, WM_COMMAND, IDM_FORMAT_UNDERLINE, 0); Pump();
    r.cpMin = r.cpMax = 1; SendMessageA(g_hEdit, EM_EXSETSEL, 0, (LPARAM)&r); Pump();
    Type("X");
    Check((FormatAt(1).dwEffects & CFE_UNDERLINE) != 0, "подчёркивание сохраняется после перехода курсора");
    SendMessageA(hWnd, WM_COMMAND, IDM_FORMAT_UNDERLINE, 0); Pump();

    /* сохранить, изменить, сохранить поверх, открыть */
    strcpy(g_curFile, "again.rtf");
    Check(SaveDocument(hWnd, FALSE), "первое сохранение");
    r.cpMin = r.cpMax = 0; SendMessageA(g_hEdit, EM_EXSETSEL, 0, (LPARAM)&r); Pump();
    Type("Z");
    Check(SaveDocument(hWnd, FALSE), "сохранение поверх существующего файла");
    SendMessageA(hWnd, WM_COMMAND, IDM_FILE_NEW, 0);
    OpenDocumentPath(hWnd, "again.rtf");
    GetWindowTextA(g_hEdit, buf, sizeof(buf));
    Check(strncmp(buf, "ZaXb cd ef жз", 13) == 0, "открывается то, что сохранили вторым разом");
    if (strncmp(buf, "ZaXb cd ef жз", 13)) DumpFail(buf);

    /* обычный текст в CP1251 */
    { FILE *f = fopen("plain.txt", "wb"); fputs("Первая строка\r\n\tс табом\r\n\r\nпоследняя", f); fclose(f); }
    OpenDocumentPath(hWnd, "plain.txt");
    Settings(&s);
    j = Job(&s);
    for (i = 0; j[i]; i++) if ((unsigned char)j[i] >= 0x80) j[i] = '#';
    Check(strcmp(FormatAt(0).szFaceName, g_faceNormal) == 0, ".txt открывается обычным шрифтом 10");
    Check(strncmp(j, "###### ######\n        # #####\n\n#########", 40) == 0, ".txt: строки, табуляция и пустая строка на месте");
    if (strncmp(j, "###### ######\n        # #####\n\n#########", 40)) DumpFail(j);
}

/* Листы в предпросмотре те же, что при печати по листам, при любом интервале строк. */
/* Строка ровно во все 82 колонки помещается на A4 — предупреждения «за краем листа» быть не должно. */
static void TestPreviewWidth(void)
{
    static unsigned char job[256];
    Sm6337Settings s;
    Settings(&s); s.cols = 82;
    memset(job, 'x', sizeof(job));
    ParseJob(job, 82, &s);
    Check(g_contentW <= g_paperW, "предпросмотр: 82 колонки не считаются вылезшими за лист");
    HeapFree(GetProcessHeap(), 0, g_gl); g_gl = NULL; g_glCount = 0;
    s.cols = 120;
    ParseJob(job, 120, &s);
    Check(g_contentW > g_paperW, "предпросмотр: 120 колонок — за краем листа");
    HeapFree(GetProcessHeap(), 0, g_gl); g_gl = NULL; g_glCount = 0;
}

static void TestPreviewPages(HWND hWnd)
{
    static unsigned char job[4096];
    Sm6337Settings s; int ls, i, bad = 0; DWORD n;
    (void)hWnd;
    Settings(&s); s.lines = 70;
    for (ls = 0; ls <= 36; ls += 6) {
        int perSheet = ls ? (int)((double)s.lines * 12.0 / (double)ls + 0.001) : s.lines; /* как в команде «Печать» */
        s.lineSpacing = ls;
        for (n = 0, i = 0; i < perSheet; i++) { job[n++] = 'x'; job[n++] = 13; job[n++] = 10; }
        ParseJob(job, n, &s);
        if (g_pages != 1) bad++;                     /* ровно лист — один лист */
        HeapFree(GetProcessHeap(), 0, g_gl); g_gl = NULL;
        job[n++] = 'y';
        ParseJob(job, n, &s);
        if (g_pages != 2) bad++;                     /* на строку больше — два */
        if (bad) printf("     интервал %d: на лист %d, в предпросмотре %d\n", ls, perSheet, g_linesPerPage);
        HeapFree(GetProcessHeap(), 0, g_gl); g_gl = NULL; g_glCount = 0;
        if (bad) break;
    }
    Check(bad == 0, "предпросмотр делит на листы так же, как печать (интервалы 0..36)");
}

/* Вставка только текста: чужой шрифт из буфера не приезжает. */
static void TestPastePlain(HWND hWnd)
{
    char buf[128]; CHARRANGE r;
    LoadRtf(hWnd, "{\\rtf1\\ansi\\ansicpg1251\\deff0{\\fonttbl{\\f0 Times New Roman;}}\\pard\\f0\\fs36\\b word\\par}");
    r.cpMin = 0; r.cpMax = 4; SendMessageA(g_hEdit, EM_EXSETSEL, 0, (LPARAM)&r);
    SendMessageA(g_hEdit, WM_COPY, 0, 0);
    SendMessageA(g_hEdit, EM_SETMODIFY, FALSE, 0);
    SendMessageA(hWnd, WM_COMMAND, IDM_FILE_NEW, 0); Pump();
    SendMessageA(hWnd, WM_COMMAND, IDM_EDIT_PASTEPLAIN, 0); Pump();
    GetWindowTextA(g_hEdit, buf, sizeof(buf));
    Check(strncmp(buf, "word", 4) == 0, "вставка без форматирования вставляет текст");
    Check(strcmp(FormatAt(0).szFaceName, g_faceNormal) == 0 && !(FormatAt(0).dwEffects & CFE_BOLD) && FormatAt(0).yHeight == 200,
          "вставленный текст — обычным шрифтом набора, не Times 18 жирным");
    SendMessageA(g_hEdit, EM_SETMODIFY, FALSE, 0);
    SendMessageA(hWnd, WM_COMMAND, IDM_FILE_NEW, 0); Pump();
    SendMessageA(g_hEdit, WM_PASTE, 0, 0); Pump();
    printf("     обычная вставка даёт шрифт: %s %ld\n", FormatAt(0).szFaceName, (long)FormatAt(0).yHeight);
}

/* «Привести к шрифтам принтера»: печать та же, а на экране — только шрифты принтера. */
static void TestPrinterFonts(HWND hWnd)
{
    static char before[65536];
    Sm6337Settings s; char *j; int i, foreign = 0;
    Settings(&s);
    LoadRtf(hWnd, "{\\rtf1\\ansi\\ansicpg1251\\deff0{\\fonttbl{\\f0 Times New Roman;}{\\f1 Arial;}{\\f2 Terminal;}"
                  "{\\f3 Small Fonts;}{\\f4 Courier New;}{\\f5 SM6337 Mono 12;}}\\pard\\f0\\fs28 times \\b bold\\b0\\par "
                  "\\pard\\qc\\f1\\fs36 arial\\par\\pard\\f2\\fs20 term \\f3 small \\f4\\fs28 wide\\fs24  plain\\par\\f5\\fs20 own\\par}");
    strcpy(before, Job(&s));
    SendMessageA(hWnd, WM_COMMAND, IDM_FORMAT_PRNFONTS, 0); Pump();
    j = Job(&s);
    Check(strcmp(before, j) == 0, "привести шрифты: задание печати не изменилось ни на байт");
    if (strcmp(before, j)) { DumpFail(before); DumpFail(j); }
    for (i = 0; i < GetWindowTextLengthA(g_hEdit) - 6; i++) {
        CHARFORMAT2A c = FormatAt(i);
        if (strncmp(c.szFaceName, "SM6337 Mono", 11) || c.yHeight != 200) foreign++;
    }
    Check(foreign == 0, "на экране остались только шрифты принтера одного кегля");
    Check((FormatAt(6).dwEffects & CFE_BOLD) != 0, "жирный сохранился");
    Check(SendMessageA(g_hEdit, EM_GETMODIFY, 0, 0) && SendMessageA(g_hEdit, EM_CANUNDO, 0, 0), "изменение видно и отменяется");
    Check(UsePrinterFonts() == 0, "повторный вызов ничего не меняет");
}

static void WriteBytes(const char *name, const void *data, size_t n)
{
    FILE *f = fopen(name, "wb"); fwrite(data, 1, n, f); fclose(f);
}

/* .txt с современного компьютера: UTF-8 с меткой и без, UTF-16, переводы строк LF. */
static void TestTextFiles(HWND hWnd)
{
    static const char want[] = "Привет, мир\r\nвторая — строка";
    static const char utf8[] = "\xEF\xBB\xBF\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82, \xD0\xBC\xD0\xB8\xD1\x80\r\n"
                               "\xD0\xB2\xD1\x82\xD0\xBE\xD1\x80\xD0\xB0\xD1\x8F \xE2\x80\x94 \xD1\x81\xD1\x82\xD1\x80\xD0\xBE\xD0\xBA\xD0\xB0";
    char got[256]; unsigned short w[64]; int i, n;
    struct { const char *name; const void *data; size_t len; const char *what; } cases[4];
    static char lf[] = "Привет, мир\nвторая — строка";
    cases[0].name = "u8bom.txt"; cases[0].data = utf8; cases[0].len = sizeof(utf8) - 1; cases[0].what = "UTF-8 с меткой";
    cases[1].name = "u8.txt"; cases[1].data = utf8 + 3; cases[1].len = sizeof(utf8) - 4; cases[1].what = "UTF-8 без метки";
    w[0] = 0xFEFF;
    n = MultiByteToWideChar(1251, 0, want, -1, (LPWSTR)(w + 1), 60);
    cases[2].name = "u16.txt"; cases[2].data = w; cases[2].len = (size_t)n * 2; cases[2].what = "UTF-16 («Юникод» из блокнота)";
    cases[3].name = "lf.txt"; cases[3].data = lf; cases[3].len = strlen(lf); cases[3].what = "CP1251 с переводами строк LF";
    for (i = 0; i < 4; i++) {
        char label[96];
        WriteBytes(cases[i].name, cases[i].data, cases[i].len);
        SendMessageA(g_hEdit, EM_SETMODIFY, FALSE, 0);
        OpenDocumentPath(hWnd, cases[i].name);
        GetWindowTextA(g_hEdit, got, sizeof(got));
        sprintf(label, "открытие: %s", cases[i].what);
        Check(strcmp(got, want) == 0, label);
        if (strcmp(got, want)) DumpFail(got);
    }
    /* и сохранение обратно в .txt: CP1251, CR LF */
    strcpy(g_curFile, "out.txt");
    SaveDocument(hWnd, FALSE);
    { FILE *f = fopen("out.txt", "rb"); n = (int)fread(got, 1, sizeof(got) - 1, f); got[n] = 0; fclose(f); }
    Check(strncmp(got, want, strlen(want)) == 0, "сохранение в .txt: CP1251 и CR LF");
    if (strncmp(got, want, strlen(want))) DumpFail(got);
}

/* Переносы на экране (по ширине листа) против переносов на печати — на случайных абзацах. */
static void TestWrapRandom(HWND hWnd)
{
    static char text[2048], job[8192], screen[8192];
    Sm6337Settings s; int round, bad = 0, lines = 0, shown = 0;
    (void)hWnd;
    srand(4321);
    for (round = 0; round < 300; round++) {
        int cols = 20 + rand() % 60, len = 20 + rand() % 300, i = 0, n, line, k = 0;
        while (i < len) {
            int w = 1 + rand() % (rand() % 8 ? 8 : 25);
            while (w-- && i < len) text[i++] = (char)('a' + rand() % 26);
            w = rand() % 10 ? 1 : 2 + rand() % 3;
            while (w-- && i < len) text[i++] = ' ';
        }
        while (i && text[i - 1] == ' ') i--;
        text[i] = 0;
        Settings(&s); s.cols = cols; g_cols = cols; g_leftMargin = 0; g_wrapPage = TRUE;
        SendMessageA(g_hEdit, EM_SETSEL, 0, -1);
        SetWindowTextA(g_hEdit, text);
        ApplyPageWidth();
        strcpy(job, Job(&s));
        { char *t = strstr(job, "<P>"); if (t) *t = 0; }
        n = (int)SendMessageA(g_hEdit, EM_GETLINECOUNT, 0, 0);
        for (line = 0; line < n; line++) {
            int got;
            *(WORD *)(screen + k) = 500;
            got = (int)SendMessageA(g_hEdit, EM_GETLINE, line, (LPARAM)(screen + k));
            while (got && (screen[k + got - 1] == ' ' || screen[k + got - 1] == '\r')) got--;
            k += got;
            if (line < n - 1) screen[k++] = '\n';
        }
        screen[k] = 0;
        { /* в задании хвостовых пробелов нет — сравниваем строки без них */
            size_t a = strlen(job);
            while (a && (job[a - 1] == '\n' || job[a - 1] == ' ')) job[--a] = 0;
        }
        lines += n;
        if (strcmp(job, screen)) {
            bad++;
            if (!shown++) printf("     расхождение при ширине %d:\n---- печать\n%s\n---- экран\n%s\n----\n", cols, job, screen);
        }
    }
    printf("     300 абзацев, %d строк, расхождений: %d\n", lines, bad);
    Check(bad == 0, "переносы на экране совпадают с печатью (300 случайных абзацев)");
    g_cols = 82; ApplyPageWidth();
}

/* Строка состояния: лист, строка и знак под курсором. */
static void TestCaretPos(HWND hWnd)
{
    static char text[600]; char out[128]; CHARRANGE r; int i;
    for (i = 0; i < 12; i++) sprintf(text + strlen(text), "line%d\r\n", i + 1);
    SendMessageA(g_hEdit, EM_SETSEL, 0, -1);
    SetWindowTextA(g_hEdit, text);
    g_cols = 40; g_lines = 5; g_lineSpacing = 0; g_printFileName = FALSE; g_wrapPage = TRUE; g_pageMode = SM_PAGEMODE_SOFTWARE;
    ApplyPageWidth();
    r.cpMin = r.cpMax = (LONG)SendMessageA(g_hEdit, EM_LINEINDEX, 6, 0) + 2;
    SendMessageA(g_hEdit, EM_EXSETSEL, 0, (LPARAM)&r);
    FormatCaretPos(out);
    Check(strncmp(out, "Лист 2, строка 2, знак 3", strlen("Лист 2, строка 2, знак 3")) == 0, "позиция курсора: лист, строка, знак");
    if (strncmp(out, "Лист 2", 6)) DumpFail(out);
    g_wrapPage = FALSE; FormatCaretPos(out);
    Check(strncmp(out, "строка 7, знак 3", strlen("строка 7, знак 3")) == 0, "без переноса по листу — только строка и знак");
    g_wrapPage = TRUE; g_cols = 82; g_lines = 70; ApplyPageWidth();
    (void)hWnd;
}

/* «Создать» и «Открыть» начинают с обычного набора, а не с того, что было включено в прошлом документе. */
static void TestNewResetsTyping(HWND hWnd)
{
    SendMessageA(g_hEdit, EM_SETMODIFY, FALSE, 0);
    SendMessageA(hWnd, WM_COMMAND, IDM_FILE_NEW, 0); Pump();
    SendMessageA(hWnd, WM_COMMAND, IDM_FORMAT_BOLD, 0); Pump();
    SendMessageA(hWnd, WM_COMMAND, IDM_FORMAT_PITCH17, 0); Pump();
    Type("x");
    SendMessageA(g_hEdit, EM_SETMODIFY, FALSE, 0);
    SendMessageA(hWnd, WM_COMMAND, IDM_FILE_NEW, 0); Pump();
    Check(!SendMessageA(g_hToolbar, TB_ISBUTTONCHECKED, IDM_FORMAT_BOLD, 0) && !g_typing.bold, "«Создать»: кнопка «жирный» отжата");
    Type("y");
    Check(!(FormatAt(0).dwEffects & CFE_BOLD) && !strcmp(FormatAt(0).szFaceName, g_faceNormal), "«Создать»: набор снова обычный (не жирный, шаг 10)");
    SendMessageA(hWnd, WM_COMMAND, IDM_FORMAT_UNDERLINE, 0); Pump();
    SendMessageA(g_hEdit, EM_SETMODIFY, FALSE, 0);
    WriteBytes("t.txt", "abc", 3);
    OpenDocumentPath(hWnd, "t.txt"); Pump();
    { CHARRANGE r; r.cpMin = r.cpMax = 3; SendMessageA(g_hEdit, EM_EXSETSEL, 0, (LPARAM)&r); Pump(); }
    Type("d");
    Check(!(FormatAt(3).dwEffects & CFE_UNDERLINE), "«Открыть»: подчёркивание из прошлого документа не тянется");
    SendMessageA(g_hEdit, EM_SETMODIFY, FALSE, 0);
}

/* Список последних файлов: порядок, меню, открытие и пропавший файл. */
static void TestRecent(HWND hWnd)
{
    HMENU file = GetSubMenu(GetMenu(hWnd), 0);
    char item[MAX_PATH + 8] = "", buf[32];
    int i;
    for (i = 0; i < RECENT_MAX; i++) g_recent[i][0] = 0;
    SaveRecent();
    WriteBytes("r1.txt", "one", 3); WriteBytes("r2.txt", "two", 3); WriteBytes("r&3.txt", "three", 5);
    SendMessageA(g_hEdit, EM_SETMODIFY, FALSE, 0);
    OpenDocumentPath(hWnd, "r1.txt"); OpenDocumentPath(hWnd, "r2.txt"); OpenDocumentPath(hWnd, "r&3.txt"); OpenDocumentPath(hWnd, "r1.txt");
    Check(strstr(g_recent[0], "r1.txt") && strstr(g_recent[1], "r&3.txt") && strstr(g_recent[2], "r2.txt") && !g_recent[3][0],
          "последние файлы: свежий первым, без повторов");
    UpdateRecentMenu(file);
    UpdateRecentMenu(file); /* повторно — пункты не должны удваиваться */
    GetMenuStringA(file, IDM_FILE_RECENT + 1, item, sizeof(item), MF_BYCOMMAND);
    printf("     пункт меню: %s\n", item);
    Check(!strncmp(item, "&2 ", 3) && strstr(item, "r&&3.txt"), "пункт меню с номером, & в имени не теряется");
    SendMessageA(hWnd, WM_COMMAND, IDM_FILE_RECENT + 2, 0); Pump();
    GetWindowTextA(g_hEdit, buf, sizeof(buf));
    Check(!strcmp(buf, "two"), "выбор пункта открывает файл");
    DeleteFileA("r1.txt");
    SendMessageA(hWnd, WM_COMMAND, IDM_FILE_RECENT + 1, 0); Pump();
    for (i = 0; i < RECENT_MAX; i++) if (strstr(g_recent[i], "r1.txt")) break;
    GetWindowTextA(g_hEdit, buf, sizeof(buf));
    Check(i == RECENT_MAX && !strcmp(buf, "two"), "пропавший файл убирается из списка, открытый документ остаётся");
}

/* Выключение Windows не должно молча терять несохранённое; имя файла запоминается полным. */
static void TestShutdown(HWND hWnd)
{
    WriteBytes("rel.txt", "abc", 3);
    SendMessageA(g_hEdit, EM_SETMODIFY, FALSE, 0);
    OpenDocumentPath(hWnd, "rel.txt");
    Check(g_curFile[1] == ':' && strstr(g_curFile, "\\rel.txt"), "относительное имя запоминается полным путём");
    g_boxes = 0;
    Check(SendMessageA(hWnd, WM_QUERYENDSESSION, 0, 0) && g_boxes == 0, "выключение без правок не задаёт вопросов");
    SendMessageA(g_hEdit, EM_SETMODIFY, TRUE, 0);
    g_boxes = 0;
    SendMessageA(hWnd, WM_QUERYENDSESSION, 0, 0);
    Check(g_boxes == 1, "выключение с несохранённым текстом спрашивает о сохранении");
    SendMessageA(g_hEdit, EM_SETMODIFY, FALSE, 0);
}

/* Word-овский .doc и прочее двоичное не открывается, документ на экране не трогается. */
static void TestBinary(HWND hWnd)
{
    char buf[32];
    WriteBytes("t.txt", "keep", 4);
    WriteBytes("w.doc", "\xD0\xCF\x11\xE0\0\0\0\0junk", 12);
    SendMessageA(g_hEdit, EM_SETMODIFY, FALSE, 0);
    OpenDocumentPath(hWnd, "t.txt");
    g_boxes = 0;
    Check(!OpenDocumentPath(hWnd, "w.doc") && g_boxes == 1, "двоичный файл не открывается, есть сообщение");
    GetWindowTextA(g_hEdit, buf, sizeof(buf));
    Check(!strcmp(buf, "keep") && strstr(g_curFile, "t.txt"), "прежний документ остаётся на месте");
    WriteBytes("dos.txt", "old\x1A\0\0\0", 7);
    g_boxes = 0;
    Check(OpenDocumentPath(hWnd, "dos.txt") && g_boxes == 0, "DOS-текст с нулями в хвосте открывается");
}

/* UTF-8 со знаками вне CP1251: открывается, но с предупреждением; обычный UTF-8 — молча. */
static void TestLossy(HWND hWnd)
{
    WriteBytes("u.txt", "\xD0\xB4\xD0\xB0", 4);
    SendMessageA(g_hEdit, EM_SETMODIFY, FALSE, 0);
    g_boxes = 0;
    Check(OpenDocumentPath(hWnd, "u.txt") && g_boxes == 0, "русский UTF-8 открывается без вопросов");
    WriteBytes("u2.txt", "\xD0\xB4 \xE2\x98\xBA", 6);
    Check(OpenDocumentPath(hWnd, "u2.txt") && g_boxes == 1, "знаки вне кодировки — предупреждение о потере");
}

/* «Создать» и открытие .txt после жирного центрованного документа начинают с чистого листа. */
static void TestInherit(HWND hWnd)
{
    int pass;
    for (pass = 0; pass < 2; pass++) {
        CHARFORMAT2A cf; PARAFORMAT pf; CHARRANGE all = { 0, -1 }, end = { 100000, 100000 };
        LoadRtf(hWnd, RTF_HEAD "\\qc\\li720\\b\\ul\\f1\\fs20 Bold\\par}");
        SendMessageA(g_hEdit, EM_EXSETSEL, 0, (LPARAM)&end);
        SendMessageA(g_hEdit, EM_SETMODIFY, FALSE, 0);
        if (pass == 0) {
            SendMessageA(hWnd, WM_COMMAND, IDM_FILE_NEW, 0);
            SendMessageA(g_hEdit, EM_REPLACESEL, TRUE, (LPARAM)"new");
        } else {
            WriteBytes("plain2.txt", "one\r\ntwo", 8);
            OpenDocumentPath(hWnd, "plain2.txt");
        }
        SendMessageA(g_hEdit, EM_EXSETSEL, 0, (LPARAM)&all);
        ZeroMemory(&cf, sizeof(cf)); cf.cbSize = sizeof(cf);
        SendMessageA(g_hEdit, EM_GETCHARFORMAT, 1, (LPARAM)&cf);
        ZeroMemory(&pf, sizeof(pf)); pf.cbSize = sizeof(pf);
        SendMessageA(g_hEdit, EM_GETPARAFORMAT, 0, (LPARAM)&pf);
        printf("     шрифт %s, эффекты %lx, выравнивание %d, отступ %ld\n", cf.szFaceName,
               (unsigned long)cf.dwEffects, (int)pf.wAlignment, (long)pf.dxStartIndent);
        Check(!(cf.dwEffects & (CFE_BOLD | CFE_UNDERLINE)) && !strcmp(cf.szFaceName, "SM6337 Mono 10") &&
              pf.wAlignment == PFA_LEFT && pf.dxStartIndent == 0,
              pass ? "открытый .txt не наследует оформление прежнего документа"
                   : "новый документ не наследует оформление прежнего");
        SendMessageA(g_hEdit, EM_SETMODIFY, FALSE, 0);
    }
}

/* Правка одного только оформления тоже помечает документ изменённым — иначе закроется без вопроса. */
static void TestFormatModify(HWND hWnd)
{
    static const struct { UINT id; const char *name; } cmd[] = {
        { IDM_FORMAT_BOLD, "жирный" }, { IDM_FORMAT_UNDERLINE, "подчёркнутый" }, { IDM_FORMAT_PITCH12, "шаг 12" },
        { IDM_FORMAT_DOUBLESTRIKE, "двойная печать" }, { IDM_FORMAT_EXPANDED, "расширенная" },
        { IDM_FORMAT_SUPERSCRIPT, "верхний индекс" }, { IDM_PARA_CENTER, "по центру" }, { IDM_PARA_JUSTIFY, "по ширине" },
        { IDM_PARA_INDENT, "отступ" } };
    int i;
    for (i = 0; i < (int)(sizeof(cmd) / sizeof(cmd[0])); i++) {
        CHARRANGE all = { 0, -1 };
        char what[128];
        LoadRtf(hWnd, RTF_HEAD "some words here\\par}");
        SendMessageA(g_hEdit, EM_EXSETSEL, 0, (LPARAM)&all);
        SendMessageA(g_hEdit, EM_SETMODIFY, FALSE, 0);
        SendMessageA(hWnd, WM_COMMAND, cmd[i].id, 0);
        sprintf(what, "только оформление (%s) помечает документ изменённым", cmd[i].name);
        Check(SendMessageA(g_hEdit, EM_GETMODIFY, 0, 0) != 0, what);
        SendMessageA(g_hEdit, EM_SETMODIFY, FALSE, 0);
    }
}

/* Сохранение в .txt: без оформления — молча, с оформлением — предупреждение. */
static void TestTxtWarning(HWND hWnd)
{
    static const struct { const char *rtf; int boxes; const char *what; } c[] = {
        { RTF_HEAD "plain\\par two\\par}", 0, ".txt без оформления сохраняется молча" },
        { RTF_HEAD "one \\b two\\b0\\par}", 1, ".txt: часть текста жирная — предупреждение" },
        { RTF_HEAD "\\qc mid\\par}", 1, ".txt: выравнивание — предупреждение" },
        { RTF_HEAD "\\f1 small\\par}", 1, ".txt: другой шаг печати — предупреждение" } };
    int i;
    for (i = 0; i < 4; i++) {
        CHARRANGE r = { 2, 3 }, got;
        WriteBytes("warn.txt", "x", 1);
        LoadRtf(hWnd, c[i].rtf);
        strcpy(g_curFile, "warn.txt");
        SendMessageA(g_hEdit, EM_EXSETSEL, 0, (LPARAM)&r);
        g_boxes = 0;
        SaveDocument(hWnd, FALSE);
        SendMessageA(g_hEdit, EM_EXGETSEL, 0, (LPARAM)&got);
        Check(g_boxes == c[i].boxes && got.cpMin == 2 && got.cpMax == 3, c[i].what);
    }
    g_curFile[0] = 0;
}

/* Бланки: подчёркнутые пробелы в конце строки и подчёркнутый таб должны печататься чертой. */
static void TestBlanks(HWND hWnd)
{
    Sm6337Settings s; char *j;
    Settings(&s); s.cols = 40;
    LoadRtf(hWnd, RTF_HEAD "Sign \\ul       \\ul0\\par}");
    j = Job(&s);
    /* первый пробел после \\ul — разделитель RTF, поэтому подчёркнутых шесть */
    Check(strncmp(j, "Sign <-1>      <-0>", 19) == 0, "подчёркнутые пробелы в конце строки печатаются");
    if (strncmp(j, "Sign <-1>      <-0>", 19)) DumpFail(j);
    LoadRtf(hWnd, RTF_HEAD "Name \\ul\\tab\\tab\\ul0  end\\par}");
    j = Job(&s);
    Check(strncmp(j, "Name <-1>           <-0> end", 28) == 0, "подчёркнутый таб печатается чертой");
    if (strncmp(j, "Name <-1>           <-0> end", 28)) DumpFail(j);
    LoadRtf(hWnd, RTF_HEAD "\\qc title   \\par}");
    j = Job(&s);
    Check(strncmp(j, "                  title", 23) == 0 && !strstr(j, "title "), "обычные пробелы в конце по-прежнему не сдвигают центр");
    if (strncmp(j, "                  title", 23)) DumpFail(j);
}

/* Что меню обещает («... Ctrl+B»), то и должно нажиматься. */
static void TestShortcuts(HWND hWnd)
{
    HMENU bar = BuildMenu();
    int m, i, bad = 0, checked = 0;
    (void)hWnd;
    for (m = 0; m < GetMenuItemCount(bar); m++) {
        HMENU sub = GetSubMenu(bar, m);
        for (i = 0; i < GetMenuItemCount(sub); i++) {
            char text[128] = ""; const char *k; UINT id; int a, found = 0;
            BYTE mods = FVIRTKEY | FCONTROL; char key;
            GetMenuStringA(sub, i, text, sizeof(text), MF_BYPOSITION);
            k = strstr(text, "\tCtrl+");
            if (!k) continue;
            k += 6;
            if (!strncmp(k, "Shift+", 6)) { mods |= FSHIFT; k += 6; }
            key = *k;
            if (!(mods & FSHIFT) && strchr("ZXCV", key)) continue; /* это делает сам RichEdit */
            id = GetMenuItemID(sub, i);
            for (a = 0; a < (int)(sizeof(g_accels) / sizeof(g_accels[0])); a++)
                if (g_accels[a].cmd == id && g_accels[a].key == (WORD)key && g_accels[a].fVirt == mods) found = 1;
            checked++;
            if (!found) { bad++; printf("     нет клавиши для пункта: %s\n", text); }
        }
    }
    DestroyMenu(bar);
    Check(checked >= 10 && bad == 0, "у каждой подписи Ctrl+… в меню есть горячая клавиша");
}

/* «Вид»: панель и строка состояния прячутся, редактор занимает их место. */
static void TestViewToggles(HWND hWnd)
{
    RECT all, e0, e1;
    GetClientRect(hWnd, &all);
    GetWindowRect(g_hEdit, &e0);
    SendMessageA(hWnd, WM_COMMAND, IDM_VIEW_TOOLBAR, 0);
    SendMessageA(hWnd, WM_COMMAND, IDM_VIEW_STATUSBAR, 0); Pump();
    GetWindowRect(g_hEdit, &e1);
    Check(!IsWindowVisible(g_hToolbar) && !IsWindowVisible(g_hStatus) && e1.bottom - e1.top == all.bottom,
          "«Вид»: без панели и строки состояния редактор во всю высоту");
    SendMessageA(hWnd, WM_COMMAND, IDM_VIEW_TOOLBAR, 0);
    SendMessageA(hWnd, WM_COMMAND, IDM_VIEW_STATUSBAR, 0); Pump();
    GetWindowRect(g_hEdit, &e1);
    Check(IsWindowVisible(g_hToolbar) && IsWindowVisible(g_hStatus) && e1.top == e0.top && e1.bottom == e0.bottom, "и обратно на место");
}

/* Кнопки формата на выделенном: что шлётся принтеру после первого и второго нажатия. */
static void TestFormatButtons(HWND hWnd)
{
    static const struct { int cmd; const char *on; const char *name; BOOL toggles; } t[] = {
        { IDM_FORMAT_BOLD, "<E>word<F>", "жирный", TRUE },
        { IDM_FORMAT_UNDERLINE, "<-1>word<-0>", "подчёркнутый", TRUE },
        { IDM_FORMAT_DOUBLESTRIKE, "<G>word<H>", "двойная печать", TRUE },
        { IDM_FORMAT_EXPANDED, "<W1>word<W0>", "расширенный", TRUE },
        { IDM_FORMAT_SUPERSCRIPT, "<S0>word<T>", "верхний индекс", TRUE },
        { IDM_FORMAT_SUBSCRIPT, "<S1>word<T>", "нижний индекс", TRUE },
        { IDM_FORMAT_PITCH12, "<M>word<P>", "шаг 12", FALSE },
        { IDM_FORMAT_PITCH17, "<0F>word<12>", "шаг 17", FALSE },
    };
    Sm6337Settings s; CHARRANGE r; int i;
    Settings(&s);
    for (i = 0; i < (int)(sizeof(t) / sizeof(t[0])); i++) {
        char want[64], label[96], *j; BOOL on, off = TRUE;
        SendMessageA(g_hEdit, EM_SETMODIFY, FALSE, 0);
        SendMessageA(hWnd, WM_COMMAND, IDM_FILE_NEW, 0); Pump();
        SetWindowTextA(g_hEdit, "a word b"); Pump();
        r.cpMin = 2; r.cpMax = 6; SendMessageA(g_hEdit, EM_EXSETSEL, 0, (LPARAM)&r); Pump();
        SendMessageA(hWnd, WM_COMMAND, t[i].cmd, 0); Pump();
        sprintf(want, "a %s b", t[i].on);
        j = Job(&s);
        on = strncmp(j, want, strlen(want)) == 0;
        if (!on) DumpFail(j);
        if (t[i].toggles) {
            SendMessageA(hWnd, WM_COMMAND, t[i].cmd, 0); Pump();
            j = Job(&s);
            off = strncmp(j, "a word b", 8) == 0;
            if (!off) DumpFail(j);
        } else {
            SendMessageA(hWnd, WM_COMMAND, IDM_FORMAT_PITCH10, 0); Pump();
            j = Job(&s);
            off = strncmp(j, "a word b", 8) == 0;
            if (!off) DumpFail(j);
        }
        sprintf(label, "кнопка «%s»: включает и выключает", t[i].name);
        Check(on && off, label);
    }
}

/* Вставка даты: дд.мм.гггг текущим форматом набора. */
static void TestDate(HWND hWnd)
{
    char buf[64]; SYSTEMTIME st; char want[32];
    SendMessageA(g_hEdit, EM_SETMODIFY, FALSE, 0);
    SendMessageA(hWnd, WM_COMMAND, IDM_FILE_NEW, 0); Pump();
    SendMessageA(hWnd, WM_COMMAND, IDM_EDIT_DATE, 0); Pump();
    GetWindowTextA(g_hEdit, buf, sizeof(buf));
    GetLocalTime(&st);
    sprintf(want, "%02d.%02d.%04d", st.wDay, st.wMonth, st.wYear);
    Check(strcmp(buf, want) == 0 && SendMessageA(g_hEdit, EM_CANUNDO, 0, 0), "вставка даты дд.мм.гггг, отменяется");
    if (strcmp(buf, want)) DumpFail(buf);
    SendMessageA(g_hEdit, EM_SETMODIFY, FALSE, 0);
}

static void TestReplace(HWND hWnd)
{
    char text[256]; CHARRANGE r; CHARFORMAT2A cf;
    LoadRtf(hWnd, RTF_HEAD "cat dog \\b cat\\b0  dog cat\\par}");
    strcpy(g_findBuf, "cat"); strcpy(g_replBuf, "tiger"); g_findFlags = FR_DOWN;
    DoReplaceAll(hWnd);
    GetWindowTextA(g_hEdit, text, sizeof(text));
    Check(strcmp(text, "tiger dog tiger dog tiger") == 0, "заменить всё");
    if (strcmp(text, "tiger dog tiger dog tiger")) DumpFail(text);
    r.cpMin = 10; r.cpMax = 15;
    SendMessageA(g_hEdit, EM_EXSETSEL, 0, (LPARAM)&r);
    ZeroMemory(&cf, sizeof(cf)); cf.cbSize = sizeof(cf);
    SendMessageA(g_hEdit, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
    Check((cf.dwEffects & CFE_BOLD) != 0, "замена сохраняет жирный у заменяемого слова");

    strcpy(g_findBuf, "tiger"); strcpy(g_replBuf, "tiger tiger");
    DoReplaceAll(hWnd);
    GetWindowTextA(g_hEdit, text, sizeof(text));
    Check(strcmp(text, "tiger tiger dog tiger tiger dog tiger tiger") == 0, "замена на строку, содержащую искомую, не зацикливается");

    {
        /* «Заменить всё» на 300 мест должно отменяться целиком */
        static char orig[2000], now[4000];
        int i, undos = 0;
        for (i = 0; i < 300; i++) memcpy(orig + i * 4, "ab, ", 4);
        orig[1200] = 0;
        SendMessageA(hWnd, WM_COMMAND, IDM_FILE_NEW, 0);
        SetWindowTextA(g_hEdit, orig);
        SendMessageA(g_hEdit, EM_EMPTYUNDOBUFFER, 0, 0);
        strcpy(g_findBuf, "ab"); strcpy(g_replBuf, "xyz");
        DoReplaceAll(hWnd);
        while (SendMessageA(g_hEdit, EM_CANUNDO, 0, 0) && undos < 1000) { SendMessageA(g_hEdit, WM_UNDO, 0, 0); undos++; }
        GetWindowTextA(g_hEdit, now, sizeof(now));
        printf("     замен 300, шагов отмены %d\n", undos);
        Check(strcmp(now, orig) == 0, "после 300 замен отмена возвращает всё назад");
    }

    LoadRtf(hWnd, RTF_HEAD "aaa bbb aaa\\par}");
    strcpy(g_findBuf, "aaa"); strcpy(g_replBuf, "x");
    SendMessageA(g_hEdit, EM_SETSEL, 0, 0);
    DoReplaceOne(hWnd); /* первое нажатие только находит */
    DoReplaceOne(hWnd); /* второе заменяет найденное и встаёт на следующее */
    GetWindowTextA(g_hEdit, text, sizeof(text));
    SendMessageA(g_hEdit, EM_EXGETSEL, 0, (LPARAM)&r);
    Check(strcmp(text, "x bbb aaa") == 0 && r.cpMin == 6 && r.cpMax == 9, "«Заменить» по одному");
    if (strcmp(text, "x bbb aaa")) DumpFail(text);
}

int main(void)
{
    char dir[MAX_PATH] = "";
    HINSTANCE hInst = GetModuleHandleA(NULL);
    INITCOMMONCONTROLSEX icc;
    WNDCLASSA wc;
    HWND hWnd;
    char dll[MAX_PATH];

    PrepareResourceDir(hInst, dir);
    LoadPitchFonts(dir);
    GetCurrentDirectoryA(MAX_PATH, g_iniPath);
    strcat(g_iniPath, "\\harness.ini");
    LoadSettings();
    strcpy(dll, dir); strcat(dll, "riched20.dll");
    g_hRichEdit = LoadLibraryA(dll);
    if (!g_hRichEdit) { printf("FAIL riched20.dll не загрузился\n"); return 1; }

    icc.dwSize = sizeof(icc); icc.dwICC = ICC_BAR_CLASSES;
    InitCommonControlsEx(&icc);
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = WndProc; wc.hInstance = hInst; wc.lpszClassName = "SM6337EditWndClass";
    RegisterClassA(&wc);
    hWnd = CreateWindowA("SM6337EditWndClass", "harness", WS_OVERLAPPEDWINDOW, 0, 0, 800, 600, NULL, BuildMenu(), hInst, NULL);
    ShowWindow(hWnd, SW_SHOWNORMAL);
    Pump();
    SetTimer(NULL, 0, 100, CloseBoxes);
    setvbuf(stdout, NULL, _IONBF, 0);

    TestStartup(hWnd);
    TestLayout(hWnd);
    TestJustify(hWnd);
    TestRoundTrip(hWnd);
    TestNewAndLimit(hWnd);
    TestSelectionPrint(hWnd);
    TestReplace(hWnd);
    TestRuns(hWnd);
    TestBigDocument(hWnd);
    TestPrinting(hWnd);
    TestTabsMatch(hWnd);
    TestSymbols(hWnd);
    TestPageWidth(hWnd);
    TestEveryday(hWnd);
    TestPreviewPages(hWnd);
    TestPreviewWidth();
    TestPastePlain(hWnd);
    TestPrinterFonts(hWnd);
    TestTextFiles(hWnd);
    TestWrapRandom(hWnd);
    TestCaretPos(hWnd);
    TestNewResetsTyping(hWnd);
    TestRecent(hWnd);
    TestBlanks(hWnd);
    TestShutdown(hWnd);
    TestBinary(hWnd);
    TestLossy(hWnd);
    TestInherit(hWnd);
    TestFormatModify(hWnd);
    TestTxtWarning(hWnd);
    TestShortcuts(hWnd);
    TestViewToggles(hWnd);
    TestFormatButtons(hWnd);
    TestDate(hWnd);

    printf("провалов: %d из %d\n", g_failed, g_total);
    UnloadPitchFonts();
    return g_failed;
}
