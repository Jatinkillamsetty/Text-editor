#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <unistd.h>
#include <termios.h>


#define MAX_LINES 2000
#define MAX_LINE_LEN 1024
#define C_RESET   "\x1b[0m"
#define C_KEYWORD "\x1b[35m"
#define C_COMMENT "\x1b[32m"
#define C_STRING  "\x1b[33m"

#define KEY_ARROW_UP 1000
#define KEY_ARROW_DOWN 1001
#define KEY_ARROW_LEFT 1002
#define KEY_ARROW_RIGHT 1003

const char *c_keywords[] = {
    "int","char","return","if","else","for","while","void",NULL
};

enum Mode { MODE_NORMAL, MODE_INSERT, MODE_COMMAND };

int is_keyword(const char *word) {
    for (int i = 0; c_keywords[i]; i++) {
        if (strcmp(word, c_keywords[i]) == 0)
            return 1;
    }
    return 0;
}

typedef struct {
    char *lines[MAX_LINES];
    int line_count;
    int cx;
    int cy;
    enum Mode mode;
    int modified;
    char filename[256];
    char status[256];
    char *clipboard;
    char *undo_lines[MAX_LINES];
    int undo_count;
    int undo_cx, undo_cy;
    char *redo_lines[MAX_LINES];
    int redo_count;
    int redo_cx, redo_cy;
} Editor;

Editor E;

static struct termios orig_termios;

void disable_raw_mode() {
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig_termios);
}

void enable_raw_mode() {
    tcgetattr(STDIN_FILENO, &orig_termios);
    atexit(disable_raw_mode);
    struct termios raw = orig_termios;
    raw.c_lflag &= ~(ECHO | ICANON);
    raw.c_iflag &= ~(IXON | ICRNL);
    raw.c_oflag &= ~(OPOST);
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
}




char *alloc_line() {
    char *s = (char*)calloc(MAX_LINE_LEN, 1);
    return s;
}

void init_editor() {
    memset(&E, 0, sizeof(E));
    for (int i = 0; i < MAX_LINES; ++i) {
        E.lines[i] = NULL;
        E.undo_lines[i] = NULL;
        E.redo_lines[i] = NULL;
    }
    E.lines[0] = alloc_line();
    E.line_count = 1;
    E.mode = MODE_NORMAL;
    E.clipboard = NULL;
    E.filename[0] = '\0';
    E.status[0] = '\0';
    E.modified = 0;
}

void free_editor() {
    for (int i = 0; i < E.line_count; ++i) 
        free(E.lines[i]);
    for (int i = 0; i < E.undo_count; ++i) 
        free(E.undo_lines[i]);
    for (int i = 0; i < E.redo_count; ++i) 
        free(E.redo_lines[i]);
    free(E.clipboard);
}

void save_undo() {
    for (int i = 0; i < E.undo_count; ++i) 
        free(E.undo_lines[i]);
    E.undo_count = E.line_count;
    for (int i = 0; i < E.line_count; ++i)
        E.undo_lines[i] = strdup(E.lines[i]);
    E.undo_cx = E.cx;
    E.undo_cy = E.cy;
    for (int i = 0; i < E.redo_count; ++i) 
        free(E.redo_lines[i]);
    E.redo_count = 0;
}

void do_undo() {
    if (E.undo_count == 0)
        return;
    for (int i = 0; i < E.redo_count; ++i) free(E.redo_lines[i]);
    E.redo_count = E.line_count;
    for (int i = 0; i < E.line_count; ++i)
        E.redo_lines[i] = strdup(E.lines[i]);
    E.redo_cx = E.cx;
    E.redo_cy = E.cy;
    for (int i = 0; i < E.line_count; ++i) free(E.lines[i]);
    int new_count = E.undo_count;
    for (int i = 0; i < new_count; ++i)
        E.lines[i] = strdup(E.undo_lines[i]);
    E.line_count = new_count;
    E.cx = E.undo_cx;
    E.cy = E.undo_cy;
    for (int i = 0; i < E.undo_count; ++i) free(E.undo_lines[i]);
    E.undo_count = 0;
    E.modified = 1;
}

void do_redo() {
    if (E.redo_count == 0)
        return;
    for (int i = 0; i < E.undo_count; ++i) free(E.undo_lines[i]);
    E.undo_count = E.line_count;
    for (int i = 0; i < E.line_count; ++i)
        E.undo_lines[i] = strdup(E.lines[i]);
    E.undo_cx = E.cx;
    E.undo_cy = E.cy;
    for (int i = 0; i < E.line_count; ++i) free(E.lines[i]);
    int new_count = E.redo_count;
    for (int i = 0; i < new_count; ++i)
        E.lines[i] = strdup(E.redo_lines[i]);
    E.line_count = new_count;
    E.cx = E.redo_cx;
    E.cy = E.redo_cy;
    for (int i = 0; i < E.redo_count; ++i) free(E.redo_lines[i]);
    E.redo_count = 0;
    E.modified = 1;
}

void load_file(const char *filename) {
    FILE *fp = fopen(filename, "r");
    if (!fp) {
        strncpy(E.filename, filename, sizeof(E.filename)-1);
        return;
    }
    for (int i = 0; i < E.line_count; ++i) free(E.lines[i]);
    E.line_count = 0;
    char buf[MAX_LINE_LEN];
    while (fgets(buf, sizeof(buf), fp) && E.line_count < MAX_LINES) {
        size_t len = strlen(buf);
        if (len && buf[len-1] == '\n')
            buf[len-1] = '\0';
        E.lines[E.line_count++] = strdup(buf);
    }
    if (E.line_count == 0) {
        E.lines[0] = alloc_line();
        E.line_count = 1;
    }
    fclose(fp);
    strncpy(E.filename, filename, sizeof(E.filename)-1);
    E.modified = 0;
    E.cx = E.cy = 0;
}
int read_key() {
    char c;

    while (read(STDIN_FILENO, &c, 1) != 1);

    if ((unsigned char)c != '\x1b')
        return (int)c;

    char seq[2];
    if (read(STDIN_FILENO, &seq[0], 1) != 1)
        return '\x1b';

    if (read(STDIN_FILENO, &seq[1], 1) != 1)
        return '\x1b';

    if (seq[0] == '[') {
        switch (seq[1]) {
            case 'A': return KEY_ARROW_UP;
            case 'B': return KEY_ARROW_DOWN;
            case 'C': return KEY_ARROW_RIGHT;
            case 'D': return KEY_ARROW_LEFT;
        }
    }
    return '\x1b';
}


void save_file() {
    if (E.filename[0] == '\0') {
        disable_raw_mode();
        printf("\nSave as: ");
        fflush(stdout);
        if (!fgets(E.filename, sizeof(E.filename), stdin)) {
            E.filename[0] = '\0';
            enable_raw_mode();
            return;
        }
        E.filename[strcspn(E.filename, "\n")] = 0;
        enable_raw_mode();
    }
    FILE *fp = fopen(E.filename, "w");
    if (!fp) {
        perror("Error saving file");
        return;
    }
    for (int i = 0; i < E.line_count; ++i)
        fprintf(fp, "%s\n", E.lines[i]);
    fclose(fp);
    E.modified = 0;
}

void syntax_highlight(const char *line) {
    int i = 0;
    if (line[0] == '/' && line[1] == '/') {
        printf(C_COMMENT "%s" C_RESET, line);
        return;
    }
    while (line[i]) {
        if (line[i] == '"') {
            printf(C_STRING "%c", line[i]);
            i++;
            while (line[i] && line[i] != '"') {
                printf("%c", line[i]);
                i++;
            }
            if (line[i] == '"') {
                printf("%c", line[i]);
                i++;
            }
            printf(C_RESET);
            continue;
        }
        if (isalpha((unsigned char)line[i])) {
            char word[64];
            int w = 0;
            while (isalnum((unsigned char)line[i]) || line[i]=='_') {
                if (w < (int)(sizeof(word)-1))
                    word[w++] = line[i];
                i++;
            }
            word[w] = '\0';
            if (is_keyword(word)) {
                printf(C_KEYWORD "%s" C_RESET, word);
            } else {
                printf("%s", word);
            }
            continue;
        }
        printf("%c", line[i]);
        i++;
    }
}
static int is_c_file(const char *filename) {
    if (!filename) return 0;
    size_t len = strlen(filename);
    if (len < 3) return 0;              
    return strcmp(filename + len - 2, ".c") == 0;
}
void refresh_screen() {
    printf("\x1b[2J");
    printf("\x1b[H");
    int show = 22;
    int i;
    for (i = 0; i < E.line_count && i < show; ++i) {
        printf("%3d  ", i+1);
        if (E.lines[i]) {
            if (is_c_file(E.filename)) {
                syntax_highlight(E.lines[i]);
            } else {
                printf("%s", E.lines[i]);
            }
        } 
        printf("\n");
    }
    for (; i < show; ++i)
        printf("->\n");
    const char *mstr = (E.mode==MODE_INSERT)?"INSERT":(E.mode==MODE_COMMAND)?"COMMAND":"NORMAL";
    printf("--- %s | %s%s | Line %d/%d Column %d ---\n",
           mstr,
           E.filename[0]?E.filename:"untitled",
           E.modified?" (modified)":"",
           E.cy+1, E.line_count, E.cx+1);
    if (E.status[0]) {
        printf("%s\n", E.status);
    }
    int cursor_row = E.cy + 1;
    int cursor_col = 6 + E.cx;
    if (cursor_row < 1) cursor_row = 1;
    if (cursor_col < 1) cursor_col = 1;
    printf("\x1b[%d;%dH", cursor_row, cursor_col);
    fflush(stdout);
}

void move_left() {
    if (E.cx > 0) {
        E.cx--;
    } else if (E.cy > 0) {
        E.cy--;
        E.cx = strlen(E.lines[E.cy]);
    }
}

void move_right() {
    if (E.cx < (int)strlen(E.lines[E.cy]))
        E.cx++;
    else if (E.cy+1 < E.line_count) {
        E.cy++;
        E.cx = 0;
    }
}


void move_up() {
    if (E.cy > 0) {
        E.cy--;
        if (E.cx > (int)strlen(E.lines[E.cy]))
            E.cx = strlen(E.lines[E.cy]);
    }
}

void move_down() {
    if (E.cy+1 < E.line_count) {
        E.cy++;
        if (E.cx > (int)strlen(E.lines[E.cy]))
            E.cx = strlen(E.lines[E.cy]);
    }
}

void insert_char(int c) {
    save_undo();
    char *line = E.lines[E.cy];
    int len = strlen(line);
    if (len + 2 >= MAX_LINE_LEN)
        return;
    memmove(line + E.cx + 1, line + E.cx, len - E.cx + 1);
    line[E.cx] = (char)c;
    E.cx++;
    E.modified = 1;
}

void insert_newline() {
    save_undo();
    if (E.line_count+1 >= MAX_LINES)
        return;
    char *line = E.lines[E.cy];
    char *newl = alloc_line();
    strcpy(newl, line + E.cx);
    line[E.cx] = '\0';
    for (int i = E.line_count; i > E.cy+1; --i) E.lines[i] = E.lines[i-1];
    E.lines[E.cy+1] = newl;
    E.line_count++;
    E.cy++;
    E.cx = 0;
    E.modified = 1;
}

void backspace() {
    if (E.cx == 0 && E.cy == 0)
        return;
    save_undo();
    if (E.cx > 0) {
        char *line = E.lines[E.cy];
        memmove(line + E.cx-1, line + E.cx, strlen(line) - (E.cx-1) + 1);
        E.cx--;
        E.modified = 1;
    } else {
        int prevlen = strlen(E.lines[E.cy-1]);
        if (prevlen + strlen(E.lines[E.cy]) < MAX_LINE_LEN) {
            strcat(E.lines[E.cy-1], E.lines[E.cy]);
            free(E.lines[E.cy]);
            for (int i = E.cy; i < E.line_count-1; ++i) E.lines[i] = E.lines[i+1];
            E.line_count--;
            E.cy--;
            E.cx = prevlen;
            E.modified = 1;
        }
    }
}

void delete_under() {
    char *line = E.lines[E.cy];
    int len = strlen(line);
    if (E.cx < len) {
        save_undo();
        memmove(line + E.cx, line + E.cx + 1, len - E.cx);
        E.modified = 1;
    } else if (E.cy + 1 < E.line_count) {
        save_undo();
        if (strlen(line) + strlen(E.lines[E.cy+1]) < MAX_LINE_LEN) {
            strcat(line, E.lines[E.cy+1]);
            free(E.lines[E.cy+1]);
            for (int i = E.cy+1; i < E.line_count-1; ++i) E.lines[i] = E.lines[i+1];
            E.line_count--;
            E.modified = 1;
        }
    }
}

void copy_line() {
    free(E.clipboard);
    E.clipboard = strdup(E.lines[E.cy]);
}

void paste_line() {
    if (!E.clipboard)
        return;
    if (E.line_count+1 >= MAX_LINES)
        return;
    save_undo();
    for (int i = E.line_count; i > E.cy+1; --i) E.lines[i] = E.lines[i-1];
    E.lines[E.cy+1] = strdup(E.clipboard);
    E.line_count++;
    E.cy++;
    E.cx = 0;
    E.modified = 1;
}

void search_and_move(const char *pattern) {
    if (!pattern || pattern[0] == '\0')
        return;
    for (int i = E.cy; i < E.line_count; ++i) {
        char *pos = strstr(E.lines[i], pattern);
        if (pos) {
            E.cy = i;
            E.cx = pos - E.lines[i];
            return;
        }
    }
    for (int i = 0; i < E.cy; ++i) {
        char *pos = strstr(E.lines[i], pattern);
        if (pos) {
            E.cy = i;
            E.cx = pos - E.lines[i];
            return;
        }
    }
}

void read_command(char *out, int size) {
    disable_raw_mode();
    if (fgets(out, size, stdin)) {
        out[strcspn(out, "\n")] = 0;
    } else {
        out[0] = '\0';
    }
    enable_raw_mode();
}

void process_key(int k) {
    if (E.mode == MODE_INSERT) {
        if (k == KEY_ARROW_UP) {
            move_up();
            return;
        }
        if (k == KEY_ARROW_DOWN) {
            move_down();
            return;
        }
        if (k == KEY_ARROW_LEFT) {
            move_left();
            return;
        }
        if (k == KEY_ARROW_RIGHT) {
            move_right();
            return;
        }
        if (k == 27) {
            E.mode = MODE_NORMAL;
            return;
        }
        if (k == 127 || k == 8) {
            backspace();
            return;
        }
        if (k == '\r' || k == '\n') {
            insert_newline();
            return;
        }
        if (k >= 32) {
            insert_char(k);
            return;
        }
    } else if (E.mode == MODE_COMMAND) {
        char cmd[512];
        printf("\n:");
        fflush(stdout);
        read_command(cmd, sizeof(cmd));
        if (strcmp(cmd, "w") == 0)
            save_file();
        else if (strcmp(cmd, "q") == 0) {
            if (E.modified) {
                printf("\nYour file is not saved\n");
            } else {
                exit(0);
            }
        } else if (strcmp(cmd, "q!") == 0) {
            exit(0);
        } else if (strcmp(cmd, "wq") == 0) {
            save_file();
            exit(0);
        } else if (cmd[0] == '/') {
            int prev_cy = E.cy, prev_cx = E.cx;
            search_and_move(cmd+1);
            if (E.cy != prev_cy || E.cx != prev_cx) {
                snprintf(E.status, sizeof(E.status), "Found \"%s\" at %d:%d", cmd+1, E.cy+1, E.cx+1);
            } else {
                snprintf(E.status, sizeof(E.status), "Not found: \"%s\"", cmd+1);
            }
        } else {
            printf("\nUnknown command: %s\n", cmd);
        }
        E.mode = MODE_NORMAL;
        return;
    } else {
        switch (k) {
            case 'h':
            case KEY_ARROW_LEFT:
                move_left();
                break;
            case 'j':
            case KEY_ARROW_DOWN:
                move_down();
                break;
            case 'k':
            case KEY_ARROW_UP:
                move_up();
                break;
            case 'l':
            case KEY_ARROW_RIGHT:
                move_right();
                break;
            case 'i':
                E.mode = MODE_INSERT;
                break;
            case 'a':
                move_right();
                E.mode = MODE_INSERT;
                break;
            case 'o':
                save_undo();
                if (E.line_count+1 < MAX_LINES) {
                    for (int i = E.line_count; i > E.cy+1; --i) E.lines[i] = E.lines[i-1];
                    E.lines[E.cy+1] = alloc_line();
                    E.line_count++;
                    E.cy++;
                    E.cx = 0;
                    E.modified = 1;
                    E.mode = MODE_INSERT;
                }
                break;
            case ':':
                E.mode = MODE_COMMAND;
                break;
            case 'u':
                do_undo();
                break;
            case 'R':
                do_redo();
                break;
            case 'y':
                copy_line();
                break;
            case 'p':
                paste_line();
                break;
            case 'x':
                delete_under();
                break;
            case 'q':
                if (E.modified) {
                    printf("\nUnsaved changes!\n");
                } else {
                    exit(0);
                }
                break;
            default:
                break;
        }
    }
}

int main(int argc, char **argv) {
    init_editor();
    if (argc > 1) load_file(argv[1]);
    enable_raw_mode();
    printf("text-editor — h/j/k/l or arrows to move, i insert, : command, q quit\n");
    while (1) {
        refresh_screen();
        int k = read_key();
        process_key(k);
    }
    disable_raw_mode();
    free_editor();
    return 0;
}