#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <ctype.h>
#include <string.h>
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <stdlib.h>
#include "console.h"

int main(void) {
    _setmode(_fileno(stdout), _O_U16TEXT);
    hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO info; GetConsoleScreenBufferInfo(hOut, &info);
    DEFAULT_ATTR = info.wAttributes;

    initialize_board();
    system("cls");
    print_board_colored();

    char line[256];
    while (1) {
        // 흑 AI 자동수(켜져 있고, 흑 차례, 선택 없음)
        if (ai_black_enabled && !white_to_move && selX == -1) {
            if (black_ai_move()) {
                system("cls"); print_board_colored();
                if (check_game_end_and_announce()) break;
                continue;
            }
        }

        wprintf(L"> ");
        if (!fgets(line, sizeof(line), stdin)) break;
        line[strcspn(line, "\r\n")] = 0;
        if (_stricmp(line, "q") == 0 || _stricmp(line, "quit") == 0 || _stricmp(line, "exit") == 0) break;

        char* tok = strtok(line, " \t");
        while (tok) {
            process_token(tok);
            tok = strtok(NULL, " \t");
        }
        system("cls");
        print_board_colored();
        if (check_game_end_and_announce()) break;
    }
    return 0;
}
//코드 리팩토링 
// h.선언 / .cpp 정의 linking
//void swap 