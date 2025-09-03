#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <ctype.h>
#include <string.h>
#include <windows.h>
#include <fcntl.h>
#include <stdlib.h>
#include <io.h>

#define SIZE 8

static HANDLE hOut;
static WORD   DEFAULT_ATTR;
static inline void set_attr(WORD a) { SetConsoleTextAttribute(hOut, a); }

static char board[SIZE][SIZE];
static int  selX = -1, selY = -1;   
static int  white_to_move = 1;      
static int  ai_black_enabled = 0;   


static int ep_r = -1, ep_c = -1;

// 캐슬링 권리
static int castle_w_k = 1, castle_w_q = 1; 
static int castle_b_k = 1, castle_b_q = 1; 

// ---------- 기물 점수 ----------
static int piece_value(char p) {
    switch (p) {
    case 'P': case 'p': return 1;
    case 'N': case 'n': return 3;
    case 'B': case 'b': return 3;
    case 'R': case 'r': return 5;
    case 'Q': case 'q': return 9;
    default: return 0;
    }
}

static int evaluate_material_total(void) {
    int score = 0;
    for (int r = 0; r < 8; r++) {
        for (int c = 0; c < 8; c++) {
            char p = board[r][c];
            if (p == '.') continue;
            int v = piece_value(p);
            if (isupper((unsigned char)p)) score += v; else score -= v;
        }
    }
    return score;
}

static int evaluate_material_for_side(int whiteSide) {
    int total = evaluate_material_total();
    return whiteSide ? total : -total;
}

static inline int in_bounds(int r, int c) { return r >= 0 && r < 8 && c >= 0 && c < 8; }
static inline int is_white(char p) { return isupper((unsigned char)p) != 0; }
static inline int same_side(char a, char b) {
    if (a == '.' || b == '.') return 0;
    return is_white(a) == is_white(b);
}

static const wchar_t* glyph_for(char p) {
    switch (p) {
    case 'K': return L"♔"; case 'Q': return L"♕"; case 'R': return L"♖";
    case 'B': return L"♗"; case 'N': return L"♘"; case 'P': return L"♙";
    case 'k': return L"♚"; case 'q': return L"♛"; case 'r': return L"♜";
    case 'b': return L"♝"; case 'n': return L"♞"; case 'p': return L"♙";
    case '.': return L" ";
    default:  return L"?";
    }
}

static void initialize_board(void) {
    const char* init[8] = {
        "rnbqkbnr",
        "pppppppp",
        "........",
        "........",
        "........",
        "........",
        "PPPPPPPP",
        "RNBQKBNR"
    };
    for (int r = 0; r < 8; r++)for (int c = 0; c < 8; c++) board[r][c] = init[r][c];
    selX = selY = -1; white_to_move = 1;
    ep_r = ep_c = -1;
    castle_w_k = castle_w_q = castle_b_k = castle_b_q = 1;
}

// ---------- 경로 체크 ----------
static int path_clear_line(int sr, int sc, int er, int ec) {
    if (sr != er && sc != ec) return 0;
    int dr = (er > sr) - (er < sr), dc = (ec > sc) - (ec < sc);
    int r = sr + dr, c = sc + dc;
    while (r != er || c != ec) { if (board[r][c] != '.') return 0; r += dr; c += dc; }
    return 1;
}
static int path_clear_diag(int sr, int sc, int er, int ec) {
    int dr = er - sr, dc = ec - sc;
    if (dr == 0 || dc == 0) return 0;
    if (abs(dr) != abs(dc)) return 0;
    dr = (dr > 0) ? 1 : -1; dc = (dc > 0) ? 1 : -1;
    int r = sr + dr, c = sc + dc;
    while (r != er || c != ec) { if (board[r][c] != '.') return 0; r += dr; c += dc; }
    return 1;
}

// ---------- 공격 판정 ----------
static int path_clear_line_b(char b[8][8], int sr, int sc, int er, int ec) {
    if (sr != er && sc != ec) return 0;
    int dr = (er > sr) - (er < sr), dc = (ec > sc) - (ec < sc);
    int r = sr + dr, c = sc + dc;
    while (r != er || c != ec) { if (b[r][c] != '.') return 0; r += dr; c += dc; }
    return 1;
}
static int path_clear_diag_b(char b[8][8], int sr, int sc, int er, int ec) {
    int dr = er - sr, dc = ec - sc;
    if (dr == 0 || dc == 0) return 0;
    if (abs(dr) != abs(dc)) return 0;
    dr = (dr > 0) ? 1 : -1; dc = (dc > 0) ? 1 : -1;
    int r = sr + dr, c = sc + dc;
    while (r != er || c != ec) { if (b[r][c] != '.') return 0; r += dr; c += dc; }
    return 1;
}
static int attacks_square_b(char b[8][8], int sr, int sc, int tr, int tc) {
    char p = b[sr][sc]; if (p == '.') return 0;
    int white = is_white(p); char P = (char)toupper((unsigned char)p);
    int dr = tr - sr, dc = tc - sc;
    switch (P) {
    case 'P':
        if (white) return (dr == -1 && (dc == 1 || dc == -1));
        else      return (dr == 1 && (dc == 1 || dc == -1));
    case 'N': return (abs(dr) == 2 && abs(dc) == 1) || (abs(dr) == 1 && abs(dc) == 2);
    case 'B': return path_clear_diag_b(b, sr, sc, tr, tc);
    case 'R': return path_clear_line_b(b, sr, sc, tr, tc);
    case 'Q': return path_clear_line_b(b, sr, sc, tr, tc) || path_clear_diag_b(b, sr, sc, tr, tc);
    case 'K': return (abs(dr) <= 1 && abs(dc) <= 1 && !(dr == 0 && dc == 0));
    }
    return 0;
}
static int attacked_by_color_b(char b[8][8], int tr, int tc, int byWhite) {
    for (int r = 0; r < 8; r++)for (int c = 0; c < 8; c++) {
        char p = b[r][c]; if (p == '.') continue;
        if (is_white(p) == byWhite) {
            if (attacks_square_b(b, r, c, tr, tc)) return 1;
        }
    }
    return 0;
}

// ---------- 캐슬링/앙파상/기본 규칙 체크(체크 여부 제외) ----------
static int can_castle(int white, int king_r, int king_c, int to_r, int to_c) {
    if (king_r != to_r || abs(to_c - king_c) != 2) return 0;
    int opp = !white;

    if (white) {
        if (king_r != 7 || king_c != 4) return 0; 
        if (to_c == 6) { 
            if (!castle_w_k) return 0;
            if (board[7][5] != '.' || board[7][6] != '.') return 0;
            char tmp[8][8]; memcpy(tmp, board, sizeof tmp);
            if (attacked_by_color_b(tmp, 7, 4, opp)) return 0;
            if (attacked_by_color_b(tmp, 7, 5, opp)) return 0;
            if (attacked_by_color_b(tmp, 7, 6, opp)) return 0;
            if (board[7][7] != 'R') return 0;
            return 1;
        }
        else if (to_c == 2) { 
            if (!castle_w_q) return 0;
            if (board[7][1] != '.' || board[7][2] != '.' || board[7][3] != '.') return 0;
            char tmp[8][8]; memcpy(tmp, board, sizeof tmp);
            if (attacked_by_color_b(tmp, 7, 4, opp)) return 0;
            if (attacked_by_color_b(tmp, 7, 3, opp)) return 0;
            if (attacked_by_color_b(tmp, 7, 2, opp)) return 0;
            if (board[7][0] != 'R') return 0;
            return 1;
        }
    }
    else {
        if (king_r != 0 || king_c != 4) return 0; 
        if (to_c == 6) { 
            if (!castle_b_k) return 0;
            if (board[0][5] != '.' || board[0][6] != '.') return 0;
            char tmp[8][8]; memcpy(tmp, board, sizeof tmp);
            if (attacked_by_color_b(tmp, 0, 4, opp)) return 0;
            if (attacked_by_color_b(tmp, 0, 5, opp)) return 0;
            if (attacked_by_color_b(tmp, 0, 6, opp)) return 0;
            if (board[0][7] != 'r') return 0;
            return 1;
        }
        else if (to_c == 2) {
            if (!castle_b_q) return 0;
            if (board[0][1] != '.' || board[0][2] != '.' || board[0][3] != '.') return 0;
            char tmp[8][8]; memcpy(tmp, board, sizeof tmp);
            if (attacked_by_color_b(tmp, 0, 4, opp)) return 0;
            if (attacked_by_color_b(tmp, 0, 3, opp)) return 0;
            if (attacked_by_color_b(tmp, 0, 2, opp)) return 0;
            if (board[0][0] != 'r') return 0;
            return 1;
        }
    }
    return 0;
}

static int rule_ok_without_check(int sr, int sc, int er, int ec) {
    char from = board[sr][sc], to = board[er][ec];
    if (from == '.') return 0;
    if (same_side(from, to)) return 0;

    int white = is_white(from);
    int dr = er - sr, dc = ec - sc;
    char F = (char)toupper((unsigned char)from);

    // 캐슬링
    if (F == 'K' && dr == 0 && (dc == 2 || dc == -2)) return can_castle(white, sr, sc, er, ec);

    switch (F) {
    case 'P': {
        int step = white ? -1 : +1;
        if (dc == 0 && dr == step && to == '.') return 1;
        if (dc == 0 && dr == 2 * step && to == '.') {
            if (white && sr == 6 && board[5][sc] == '.') return 1;
            if (!white && sr == 1 && board[2][sc] == '.') return 1;
        }
        if (dr == step && (dc == 1 || dc == -1) && to != '.') return 1;
        if (dr == step && (dc == 1 || dc == -1) && to == '.' && er == ep_r && ec == ep_c) {
            int cap_r = sr, cap_c = ec;
            if (in_bounds(cap_r, cap_c) && board[cap_r][cap_c] != '.' &&
                !same_side(from, board[cap_r][cap_c]) &&
                (char)toupper((unsigned char)board[cap_r][cap_c]) == 'P') {
                return 1;
            }
        }
        return 0;
    }
    case 'N': return (abs(dr) == 2 && abs(dc) == 1) || (abs(dr) == 1 && abs(dc) == 2);
    case 'B': return path_clear_diag(sr, sc, er, ec);
    case 'R': return path_clear_line(sr, sc, er, ec);
    case 'Q': return path_clear_line(sr, sc, er, ec) || path_clear_diag(sr, sc, er, ec);
    case 'K': return (abs(dr) <= 1 && abs(dc) <= 1 && !(dr == 0 && dc == 0));
    }
    return 0;
}

static void apply_on_copy(char b[8][8], int sr, int sc, int er, int ec) {
    char p = b[sr][sc];
    int dr = er - sr, dc = ec - sc;
    if ((char)toupper((unsigned char)p) == 'K' && dr == 0 && (dc == 2 || dc == -2)) {
        b[er][ec] = p; b[sr][sc] = '.';
        if (is_white(p)) {
            if (ec == 6) { b[7][5] = b[7][7]; b[7][7] = '.'; }
            else { b[7][3] = b[7][0]; b[7][0] = '.'; }
        }
        else {
            if (ec == 6) { b[0][5] = b[0][7]; b[0][7] = '.'; }
            else { b[0][3] = b[0][0]; b[0][0] = '.'; }
        }
        return;
    }
    if ((char)toupper((unsigned char)p) == 'P' && b[er][ec] == '.' && sc != ec) {
        int cap_r = sr, cap_c = ec;
        b[er][ec] = p; b[sr][sc] = '.';
        b[cap_r][cap_c] = '.';
        return;
    }
    b[er][ec] = p; b[sr][sc] = '.';
}

static int is_legal_move(int sr, int sc, int er, int ec, char promo) {
    if (!in_bounds(sr, sc) || !in_bounds(er, ec)) return 0;
    char from = board[sr][sc];
    if (from == '.') return 0;
    if (white_to_move != (is_white(from) ? 1 : 0)) return 0;
    if (!rule_ok_without_check(sr, sc, er, ec)) return 0;

    char b2[8][8]; memcpy(b2, board, sizeof b2);
    apply_on_copy(b2, sr, sc, er, ec);

    int myWhite = is_white(from);
    int kr = -1, kc = -1;
    for (int r = 0; r < 8; r++)for (int c = 0; c < 8; c++) {
        char p = b2[r][c];
        if (p == '.') continue;
        if (is_white(p) == myWhite && (char)toupper((unsigned char)p) == 'K') { kr = r; kc = c; }
    }
    if (kr == -1) return 0;
    if (attacked_by_color_b(b2, kr, kc, !myWhite)) return 0;
    return 1;
}

static void update_castling_rights_by_move(int sr, int sc, int er, int ec) {
    char p = board[er][ec];
    if (p == 'K') { castle_w_k = castle_w_q = 0; }
    if (p == 'k') { castle_b_k = castle_b_q = 0; }
    if (sr == 7 && sc == 0 && p == 'R') castle_w_q = 0;
    if (sr == 7 && sc == 7 && p == 'R') castle_w_k = 0;
    if (sr == 0 && sc == 0 && p == 'r') castle_b_q = 0;
    if (sr == 0 && sc == 7 && p == 'r') castle_b_k = 0;
}
static void update_castling_rights_by_capture_square(int cap_r, int cap_c) {
    if (cap_r == 7 && cap_c == 0) castle_w_q = 0;
    if (cap_r == 7 && cap_c == 7) castle_w_k = 0;
    if (cap_r == 0 && cap_c == 0) castle_b_q = 0;
    if (cap_r == 0 && cap_c == 7) castle_b_k = 0;
}

static void apply_move(int sr, int sc, int er, int ec, char promo) {
    char from = board[sr][sc];
    int white = is_white(from);
    int dr = er - sr, dc = ec - sc;

    ep_r = ep_c = -1;

    // 캐슬링
    if ((char)toupper((unsigned char)from) == 'K' && dr == 0 && (dc == 2 || dc == -2)) {
        board[er][ec] = from; board[sr][sc] = '.';
        if (white) {
            if (ec == 6) { board[7][5] = board[7][7]; board[7][7] = '.'; }
            else { board[7][3] = board[7][0]; board[7][0] = '.'; }
            castle_w_k = castle_w_q = 0;
        }
        else {
            if (ec == 6) { board[0][5] = board[0][7]; board[0][7] = '.'; }
            else { board[0][3] = board[0][0]; board[0][0] = '.'; }
            castle_b_k = castle_b_q = 0;
        }
        selX = selY = -1; white_to_move ^= 1;
        return;
    }

    // 앙파상
    if ((char)toupper((unsigned char)from) == 'P' && board[er][ec] == '.' && sc != ec) {
        int cap_r = sr, cap_c = ec;
        if (board[cap_r][cap_c] != '.') {
            update_castling_rights_by_capture_square(cap_r, cap_c);
        }
        board[er][ec] = from; board[sr][sc] = '.';
        board[cap_r][cap_c] = '.';
        // 승진
        if (white && er == 0) {
            char up = (promo ? (char)toupper((unsigned char)promo) : 'Q');
            if (strchr("QRBN", up) == NULL) up = 'Q';
            board[er][ec] = up;
        }
        else if (!white && er == 7) {
            char lo = (promo ? (char)tolower((unsigned char)promo) : 'q');
            if (strchr("qrbn", lo) == NULL) lo = 'q';
            board[er][ec] = lo;
        }
    }
    else {
        // 일반 이동/캡처
        if (board[er][ec] != '.') {
            update_castling_rights_by_capture_square(er, ec);
        }
        board[er][ec] = from; board[sr][sc] = '.';
        // 폰 2칸 → 앙파상 타겟 설정
        if ((char)toupper((unsigned char)from) == 'P' && abs(dr) == 2) {
            ep_r = (sr + er) / 2; ep_c = sc;
        }
        // 승진
        if ((char)toupper((unsigned char)from) == 'P') {
            if (white && er == 0) {
                char up = (promo ? (char)toupper((unsigned char)promo) : 'Q');
                if (strchr("QRBN", up) == NULL) up = 'Q';
                board[er][ec] = up;
            }
            else if (!white && er == 7) {
                char lo = (promo ? (char)tolower((unsigned char)promo) : 'q');
                if (strchr("qrbn", lo) == NULL) lo = 'q';
                board[er][ec] = lo;
            }
        }
    }
    update_castling_rights_by_move(sr, sc, er, ec);

    selX = selY = -1; white_to_move ^= 1;
}

static inline WORD cell_attr(int r, int c, char ch) {
    int light = ((r + c) & 1) == 0;
    WORD bg = light ? (BACKGROUND_RED | BACKGROUND_GREEN | BACKGROUND_INTENSITY)
        : (BACKGROUND_GREEN | BACKGROUND_INTENSITY);

    WORD FG_RED_BRIGHT = FOREGROUND_RED | FOREGROUND_INTENSITY;
    WORD FG_BLUE_BRIGHT = FOREGROUND_BLUE | FOREGROUND_INTENSITY;
    WORD FG_EMPTY_DARK = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY;
    WORD FG_EMPTY_LIGHT = 0;

    WORD fg;
    if (ch == '.') fg = light ? FG_EMPTY_LIGHT : FG_EMPTY_DARK;
    else        fg = is_white(ch) ? FG_RED_BRIGHT : FG_BLUE_BRIGHT;

    WORD PURPLE = BACKGROUND_RED | BACKGROUND_BLUE | BACKGROUND_INTENSITY;
    if (selX == r && selY == c) bg = PURPLE;
    else if (selX != -1 && isupper((unsigned char)board[selX][selY]) == white_to_move &&
        ((toupper((unsigned char)board[selX][selY]) == 'N' ?
            ((abs(r - selX) == 2 && abs(c - selY) == 1) || (abs(r - selX) == 1 && abs(c - selY) == 2))
            : 1)) 
        ) {
        if ((selX != r || selY != c) && isupper((unsigned char)board[selX][selY]) == white_to_move) {
            extern int is_legal_move(int, int, int, int, char);
            if (is_legal_move(selX, selY, r, c, 0)) bg = PURPLE;
        }
    }

    return fg | bg;
}

static void print_board_colored(void) {
    int mat = evaluate_material_total();
    wprintf(L"   A  B  C  D  E  F  G  H        (Material: White%+d)\n", mat);
    for (int i = 0; i < 8; i++) {
        int r = i, rank = 8 - i;
        wprintf(L"%d ", rank);
        for (int c = 0; c < 8; c++) {
            WORD a = cell_attr(r, c, board[r][c]);
            set_attr(a);
            wprintf(L" %-2ls", glyph_for(board[r][c]));
            set_attr(DEFAULT_ATTR);
        }
        wprintf(L" %d\n", rank);
    }
    set_attr(DEFAULT_ATTR);
    wprintf(L"   A  B  C  D  E  F  G  H\n");
    wprintf(L"%ls Turn   %ls\n\n",
        white_to_move ? L"RED" : L"BLUE",
        ai_black_enabled ? L"(BLUE AI: ON)" : L"(BLUE AI: OFF)");
}

// ---------- 좌표 파싱 ----------
static int parse_square(const char* s, int* out_r, int* out_c) {
    if (!s || strlen(s) < 2) return 0;
    char f = (char)tolower((unsigned char)s[0]);
    char rk = s[1];
    if (f < 'a' || f>'h') return 0;
    if (rk < '1' || rk>'8') return 0;
    int c = f - 'a';
    int rank = rk - '0';
    int r = 8 - rank;
    *out_r = r; *out_c = c;
    return 1;
}

// ---------- 체크/메이트/스테일메이트 판정 ----------
static int king_in_check_now(int sideWhite) {
    int kr = -1, kc = -1;
    for (int r = 0; r < 8; r++)for (int c = 0; c < 8; c++) {
        char p = board[r][c];
        if (p == '.') continue;
        if (is_white(p) == sideWhite && (char)toupper((unsigned char)p) == 'K') { kr = r; kc = c; }
    }
    if (kr == -1) return 0;
    return attacked_by_color_b(board, kr, kc, !sideWhite);
}

static int has_any_legal_move_for_side(int sideWhite) {
    int saveTurn = white_to_move;
    white_to_move = sideWhite ? 1 : 0;
    for (int sr = 0; sr < 8; ++sr) {
        for (int sc = 0; sc < 8; ++sc) {
            char p = board[sr][sc];
            if (p == '.') continue;
            if (is_white(p) != (sideWhite ? 1 : 0)) continue;
            for (int er = 0; er < 8; ++er) {
                for (int ec = 0; ec < 8; ++ec) {
                    if (!rule_ok_without_check(sr, sc, er, ec)) continue;
                    if (is_legal_move(sr, sc, er, ec, 0)) { white_to_move = saveTurn; return 1; }
                }
            }
        }
    }
    white_to_move = saveTurn;
    return 0;
}

static int check_game_end_and_announce(void) {
    int sideNow = white_to_move ? 1 : 0;
    int in_check = king_in_check_now(sideNow);
    int hasMove = has_any_legal_move_for_side(sideNow);

    if (!hasMove) {
        if (in_check) {
            wprintf(L" 체크메이트 %ls 승 \n",
                sideNow ? L"BLUE" : L"RED");
        }
        else {
            wprintf(L" 스테일메이트(무승부) \n");
        }
        return 1; 
    }
    if (in_check) {
        wprintf(L"(체크!)\n");
    }
    return 0;
}

// ---------- 명령/토큰 처리 ----------
static int is_legal_move(int sr, int sc, int er, int ec, char promo); 

static void process_token(const char* tok) {
    if (!tok || !*tok) return;

    // ai on/off
    if (_stricmp(tok, "ai") == 0 || _stricmp(tok, "aion") == 0 || _stricmp(tok, "ai_on") == 0) { ai_black_enabled = 1; return; }
    if (_stricmp(tok, "aioff") == 0 || _stricmp(tok, "ai_off") == 0) { ai_black_enabled = 0; return; }

    char buf[16] = { 0 }; strncpy(buf, tok, 15);
    for (char* p = buf; *p; ++p)*p = (char)tolower((unsigned char)*p);

    // 캐슬링
    if (strcmp(buf, "o-o") == 0 || strcmp(buf, "0-0") == 0) {
        int sr = white_to_move ? 7 : 0, sc = 4;
        int er = sr, ec = 6;
        if (is_legal_move(sr, sc, er, ec, 0)) apply_move(sr, sc, er, ec, 0);
        else wprintf(L"불법 수(캐슬링 실패).\n");
        return;
    }
    if (strcmp(buf, "o-o-o") == 0 || strcmp(buf, "0-0-0") == 0) {
        int sr = white_to_move ? 7 : 0, sc = 4;
        int er = sr, ec = 2;
        if (is_legal_move(sr, sc, er, ec, 0)) apply_move(sr, sc, er, ec, 0);
        else wprintf(L"불법 수(캐슬링 실패).\n");
        return;
    }

    // 5글자: e7e8q (승진)
    if (strlen(buf) == 5) {
        char s1[3] = { buf[0],buf[1],0 };
        char s2[3] = { buf[2],buf[3],0 };
        char prm = buf[4];
        int sr, sc, er, ec;
        if (!parse_square(s1, &sr, &sc) || !parse_square(s2, &er, &ec)) { wprintf(L"형식 오류.\n"); return; }
        if (!is_legal_move(sr, sc, er, ec, prm)) { wprintf(L"불법 수입니다.\n"); selX = selY = -1; return; }
        apply_move(sr, sc, er, ec, prm);
        return;
    }

    // 4글자: d2d4
    if (strlen(buf) == 4) {
        char s1[3] = { buf[0],buf[1],0 };
        char s2[3] = { buf[2],buf[3],0 };
        int sr, sc, er, ec;
        if (!parse_square(s1, &sr, &sc) || !parse_square(s2, &er, &ec)) { wprintf(L"형식 오류.\n"); return; }
        if (!is_legal_move(sr, sc, er, ec, 0)) { wprintf(L"불법 수입니다.\n"); selX = selY = -1; return; }
        apply_move(sr, sc, er, ec, 0);
        return;
    }

    // 3글자: d8q (선택 상태에서 목적지+승진)
    if (strlen(buf) == 3) {
        char s2[3] = { buf[0],buf[1],0 };
        char prm = buf[2];
        int er, ec;
        if (!parse_square(s2, &er, &ec)) { wprintf(L"형식 오류.\n"); return; }
        if (selX == -1) { wprintf(L"먼저 기물을 선택하세요(예: d7).\n"); return; }
        if (!is_legal_move(selX, selY, er, ec, prm)) { wprintf(L"불법 수입니다.\n"); selX = selY = -1; return; }
        apply_move(selX, selY, er, ec, prm);
        return;
    }

    // 2글자: d2 (선택 또는 이동)
    if (strlen(buf) == 2) {
        int r, c; if (!parse_square(buf, &r, &c)) { wprintf(L"형식 오류.\n"); return; }
        if (selX == -1) {
            if (board[r][c] == '.') { wprintf(L"빈 칸은 선택할 수 없습니다.\n"); return; }
            if (white_to_move && !is_white(board[r][c])) { wprintf(L"지금은 백 차례입니다.\n"); return; }
            if (!white_to_move && is_white(board[r][c])) { wprintf(L"지금은 흑 차례입니다.\n"); return; }
            selX = r; selY = c;
        }
        else {
            if (r == selX && c == selY) { selX = selY = -1; return; }
            if (is_legal_move(selX, selY, r, c, 0)) { apply_move(selX, selY, r, c, 0); }
            else {
                if (board[r][c] != '.' && same_side(board[selX][selY], board[r][c])) { selX = r; selY = c; }
                else { wprintf(L"불법 수입니다.\n"); selX = selY = -1; }
            }
        }
        return;
    }

    wprintf(L"형식 오류: d2 (선택) → d4 (이동), d7d8q(승진), o-o / o-o-o.\n");
}

static int evaluate_material_total_b(char b[8][8]) {
    int score = 0;
    for (int r = 0; r < 8; r++) {
        for (int c = 0; c < 8; c++) {
            char p = b[r][c];
            if (p == '.') continue;
            int v;
            switch (p) {
            case 'P': case 'p': v = 1; break;
            case 'N': case 'n': v = 3; break;
            case 'B': case 'b': v = 3; break;
            case 'R': case 'r': v = 5; break;
            case 'Q': case 'q': v = 9; break;
            default: v = 0; break; // K
            }
            if (isupper((unsigned char)p)) score += v; else score -= v;
        }
    }
    return score; 
}


static int black_ai_move(void) {
    if (white_to_move != 0) return 0; 

    int best_found = 0;
    int best_sr = -1, best_sc = -1, best_er = -1, best_ec = -1;
    char best_promo = 0;
    int best_score = -1000000;

    int base_total = evaluate_material_total(); 
    int base_for_black = -base_total;          

    for (int sr = 0; sr < 8; ++sr) {
        for (int sc = 0; sc < 8; ++sc) {
            char p = board[sr][sc];
            if (p == '.') continue;
            if (is_white(p)) continue; 

            for (int er = 0; er < 8; ++er) {
                for (int ec = 0; ec < 8; ++ec) {
                    if (!rule_ok_without_check(sr, sc, er, ec)) continue;
                    if (!is_legal_move(sr, sc, er, ec, 0)) {
                        if ((char)toupper((unsigned char)p) == 'P' && er == 7) {
                            if (!is_legal_move(sr, sc, er, ec, 'q')) continue;
                        }
                        else continue;
                    }

                  
                    char b2[8][8]; memcpy(b2, board, sizeof b2);
                    char promo_try = 0;
                    if ((char)toupper((unsigned char)p) == 'P' && er == 7) promo_try = 'q';
                    apply_on_copy(b2, sr, sc, er, ec);

                    int total_b = evaluate_material_total_b(b2); 
                    int score_for_black = -total_b;

              
                    int capture_bonus = (board[er][ec] != '.'); 
                    int tie_breaker = capture_bonus ? 1 : 0;


                    if (!best_found || score_for_black > best_score ||
                        (score_for_black == best_score && tie_breaker)) {
                        best_found = 1;
                        best_score = score_for_black;
                        best_sr = sr; best_sc = sc; best_er = er; best_ec = ec;
                        best_promo = promo_try;
                    }
                }
            }
        }
    }

    if (!best_found) return 0; 

    apply_move(best_sr, best_sc, best_er, best_ec, best_promo);
    return 1;
   
    return 0;
}
