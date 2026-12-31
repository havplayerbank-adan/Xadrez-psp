#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspgu.h>
#include <pspgum.h>
#include <cstdlib>
#include <cstring>
#include <cmath>

PSP_MODULE_INFO("XadrezPSP", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

static unsigned int __attribute__((aligned(16))) list[262144];

struct Piece { char c, t; }; // c: 'w'/'b', t: 'p','n','b','r','q','k'
struct Move  { int fr, ff, tr, tf; char promo; int ep; const char* cast; };
struct Cast  { int wK, wQ, bK, bQ; };
struct State { Piece b[8][8]; char turn; Cast cast; int epR, epF; };

static State S;
static int selR = -1, selF = -1, curR = 1, curF = 4, lvl = 0, promoMode = 0, endGame = 0;
static Move moves[256]; static int moveCount = 0;
static int animActive = 0, animAi = 0;
static float animT = 0.0f, animDur = 0.20f;
static Move animMove; static Piece animPiece;
static int lastFr = -1, lastFf = -1, lastTr = -1, lastTf = -1;

static int valOf(char t) {
    switch (t) { case 'p': return 1; case 'n': return 3; case 'b': return 3; case 'r': return 5; case 'q': return 9; default: return 100; }
}
static int inBounds(int r, int f) { return r >= 0 && r < 8 && f >= 0 && f < 8; }

static void drawRect(float x, float y, float w, float h, unsigned int col) {
    struct V { unsigned int c; float x, y, z; };
    V* v = (V*)sceGuGetMemory(2 * sizeof(V));
    v[0] = { col, x, y, 0 };
    v[1] = { col, x + w, y + h, 0 };
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, v);
}

static void drawLine(float x0, float y0, float x1, float y1, unsigned int col) {
    struct V { unsigned int c; float x, y, z; };
    V* v = (V*)sceGuGetMemory(2 * sizeof(V));
    v[0] = { col, x0, y0, 0 };
    v[1] = { col, x1, y1, 0 };
    sceGuDrawArray(GU_LINES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, v);
}

static void drawPoly(const float* pts, int n, float cx, float cy, float u, unsigned int col) {
    struct V { unsigned int c; float x, y, z; };
    V* v = (V*)sceGuGetMemory(n * sizeof(V));
    for (int i = 0; i < n; i++) v[i] = { col, cx + pts[i*2]*u, cy + pts[i*2+1]*u, 0 };
    sceGuDrawArray(GU_TRIANGLE_FAN, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, n, 0, v);
}

static void drawCircle(float cx, float cy, float rad, unsigned int col, int seg = 18) {
    struct V { unsigned int c; float x, y, z; };
    V* v = (V*)sceGuGetMemory((seg + 2) * sizeof(V));
    v[0] = { col, cx, cy, 0 };
    for (int i = 0; i <= seg; i++) {
        float a = (float)i * 6.2831853f / seg;
        v[i+1] = { col, cx + cosf(a)*rad, cy + sinf(a)*rad, 0 };
    }
    sceGuDrawArray(GU_TRIANGLE_FAN, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, seg + 2, 0, v);
}

static void drawPiece(Piece p, float cx, float cy, float u) {
    unsigned int fill = p.c == 'w' ? 0xfff8fafc : 0xff1e2430;
    unsigned int edge = p.c == 'w' ? 0xff1e2430 : 0xfff8fafc;
    // Base
    drawRect(cx - u*0.30f, cy + u*0.24f, u*0.60f, u*0.11f, edge);
    drawRect(cx - u*0.27f, cy + u*0.255f, u*0.54f, u*0.08f, fill);
    if (p.t == 'p') {
        float body[] = { -0.15f,0.25f, -0.07f,-0.05f, 0.07f,-0.05f, 0.15f,0.25f };
        drawPoly(body, 4, cx, cy, u, fill);
        drawCircle(cx, cy - u*0.17f, u*0.13f, edge);
        drawCircle(cx, cy - u*0.17f, u*0.095f, fill);
    } else if (p.t == 'r') {
        drawRect(cx - u*0.21f, cy - u*0.24f, u*0.42f, u*0.49f, edge);
        drawRect(cx - u*0.18f, cy - u*0.21f, u*0.36f, u*0.43f, fill);
        drawRect(cx - u*0.24f, cy - u*0.31f, u*0.48f, u*0.11f, fill);
    } else if (p.t == 'b') {
        float body[] = { -0.20f,0.25f, -0.18f,-0.08f, 0.0f,-0.36f, 0.18f,-0.08f, 0.20f,0.25f };
        drawPoly(body, 5, cx, cy, u, fill);
        drawCircle(cx, cy - u*0.41f, u*0.06f, fill);
    } else if (p.t == 'n') {
        float body[] = { -0.20f,0.25f, -0.16f,-0.20f, 0.06f,-0.36f, 0.26f,-0.12f, 0.12f,0.03f, 0.22f,0.25f };
        drawPoly(body, 6, cx, cy, u, fill);
        drawCircle(cx + u*0.08f, cy - u*0.18f, u*0.04f, edge);
    } else if (p.t == 'q') {
        float body[] = { -0.23f,0.25f, -0.29f,-0.22f, -0.11f,0.0f, 0.0f,-0.34f, 0.11f,0.0f, 0.29f,-0.22f, 0.23f,0.25f };
        drawPoly(body, 7, cx, cy, u, fill);
    } else {
        float body[] = { -0.21f,0.25f, -0.25f,-0.16f, 0.25f,-0.16f, 0.21f,0.25f };
        drawPoly(body, 4, cx, cy, u, fill);
        drawRect(cx - u*0.05f, cy - u*0.40f, u*0.10f, u*0.25f, fill);
        drawRect(cx - u*0.17f, cy - u*0.32f, u*0.34f, u*0.09f, fill);
    }
}

static int findKing(const State& s, char col, int& kr, int& kf) {
    for (int r = 0; r < 8; r++) for (int f = 0; f < 8; f++)
        if (s.b[r][f].c == col && s.b[r][f].t == 'k') { kr = r; kf = f; return 1; }
    return 0;
}

static int attacked(const State& s, int r, int f, char by) {
    int d = (by == 'w') ? 1 : -1;
    for (int df : {-1, 1}) if (inBounds(r-d, f+df) && s.b[r-d][f+df].c == by && s.b[r-d][f+df].t == 'p') return 1;
    static const int nd[8][2] = {{-2,-1},{-2,1},{-1,-2},{-1,2},{1,-2},{1,2},{2,-1},{2,1}};
    for (auto& k : nd) if (inBounds(r+k[0], f+k[1]) && s.b[r+k[0]][f+k[1]].c == by && s.b[r+k[0]][f+k[1]].t == 'n') return 1;
    for (int dr = -1; dr <= 1; dr++) for (int df = -1; df <= 1; df++)
        if ((dr || df) && inBounds(r+dr, f+df) && s.b[r+dr][f+df].c == by && s.b[r+dr][f+df].t == 'k') return 1;
    static const int dirs[8][2] = {{-1,0},{1,0},{0,-1},{0,1},{-1,-1},{-1,1},{1,-1},{1,1}};
    for (auto& dir : dirs) {
        int nr = r + dir[0], nf = f + dir[1];
        while (inBounds(nr, nf)) {
            Piece p = s.b[nr][nf];
            if (p.c) {
                if (p.c == by) {
                    int diag = dir[0] && dir[1];
                    if ((diag && (p.t == 'b' || p.t == 'q')) || (!diag && (p.t == 'r' || p.t == 'q'))) return 1;
                }
                break;
            }
            nr += dir[0]; nf += dir[1];
        }
    }
    return 0;
}

static void applyMove(State& s, const Move& m) {
    Piece p = s.b[m.fr][m.ff];
    s.b[m.fr][m.ff] = {0, 0};
    if (m.ep) s.b[m.fr][m.tf] = {0, 0};
    s.b[m.tr][m.tf] = { p.c, m.promo ? m.promo : p.t };
    if (m.cast && m.cast[0] == 'K') { s.b[m.fr][5] = s.b[m.fr][7]; s.b[m.fr][7] = {0,0}; }
    if (m.cast && m.cast[0] == 'Q') { s.b[m.fr][3] = s.b[m.fr][0]; s.b[m.fr][0] = {0,0}; }
    if (p.t == 'k') { if (p.c == 'w') { s.cast.wK = s.cast.wQ = 0; } else { s.cast.bK = s.cast.bQ = 0; } }
    if (p.t == 'r') {
        if (m.fr==0 && m.ff==0) s.cast.wQ = 0;
        if (m.fr==0 && m.ff==7) s.cast.wK = 0;
        if (m.fr==7 && m.ff==0) s.cast.bQ = 0;
        if (m.fr==7 && m.ff==7) s.cast.bK = 0;
    }
    if (p.t == 'p' && abs(m.tr - m.fr) == 2) { s.epR = (m.fr + m.tr) / 2; s.epF = m.ff; }
    else { s.epR = s.epF = -1; }
    s.turn = (s.turn == 'w') ? 'b' : 'w';
}

static int genLegal(const State& s, char col, Move* out, int maxOut) {
    Move raw[256]; int n = 0;
    char en = (col == 'w') ? 'b' : 'w';
    for (int r = 0; r < 8; r++) for (int f = 0; f < 8; f++) {
        Piece p = s.b[r][f]; if (p.c != col) continue;
        if (p.t == 'p') {
            int d = col=='w'?1:-1, st = col=='w'?1:6, pr = col=='w'?7:0;
            auto push = [&](int tr, int tf, int ep) {
                if (tr == pr) { for (char prm : {'q','r','b','n'}) if (n<256) raw[n++] = {r,f,tr,tf,prm,ep,nullptr}; }
                else if (n<256) raw[n++] = {r,f,tr,tf,0,ep,nullptr};
            };
            if (inBounds(r+d,f) && !s.b[r+d][f].c) {
                push(r+d,f,0);
                if (r==st && !s.b[r+d*2][f].c && n<256) raw[n++] = {r,f,r+d*2,f,0,0,nullptr};
            }
            for (int df : {-1,1}) if (inBounds(r+d,f+df)) {
                if (s.b[r+d][f+df].c == en) push(r+d,f+df,0);
                if (s.epR==r+d && s.epF==f+df) push(r+d,f+df,1);
            }
        } else if (p.t == 'n') {
            static const int nd[8][2] = {{-2,-1},{-2,1},{-1,-2},{-1,2},{1,-2},{1,2},{2,-1},{2,1}};
            for (auto& k : nd) if (inBounds(r+k[0],f+k[1]) && s.b[r+k[0]][f+k[1]].c!=col && n<256) raw[n++] = {r,f,r+k[0],f+k[1],0,0,nullptr};
        } else if (p.t == 'k') {
            for (int dr=-1;dr<=1;dr++) for (int df=-1;df<=1;df++)
                if ((dr||df) && inBounds(r+dr,f+df) && s.b[r+dr][f+df].c!=col && n<256) raw[n++] = {r,f,r+dr,f+df,0,0,nullptr};
            int br = col=='w'?0:7;
            if (r==br && f==4 && !attacked(s,br,4,en)) {
                int cK = col=='w'?s.cast.wK:s.cast.bK, cQ = col=='w'?s.cast.wQ:s.cast.bQ;
                if (cK && !s.b[br][5].c && !s.b[br][6].c && !attacked(s,br,5,en) && !attacked(s,br,6,en) && n<256) raw[n++]={br,4,br,6,0,0,"K"};
                if (cQ && !s.b[br][3].c && !s.b[br][2].c && !s.b[br][1].c && !attacked(s,br,3,en) && !attacked(s,br,2,en) && n<256) raw[n++]={br,4,br,2,0,0,"Q"};
            }
        } else {
            static const int dirs[8][2] = {{-1,0},{1,0},{0,-1},{0,1},{-1,-1},{-1,1},{1,-1},{1,1}};
            int start = p.t=='b'?4:0, end = p.t=='r'?4:8;
            for (int i=start;i<end;i++) {
                int nr=r+dirs[i][0], nf=f+dirs[i][1];
                while (inBounds(nr,nf)) {
                    Piece t = s.b[nr][nf];
                    if (!t.c) { if (n<256) raw[n++]={r,f,nr,nf,0,0,nullptr}; }
                    else { if (t.c!=col && n<256) raw[n++]={r,f,nr,nf,0,0,nullptr}; break; }
                    nr+=dirs[i][0]; nf+=dirs[i][1];
                }
            }
        }
    }
    int valid = 0;
    for (int i = 0; i < n && valid < maxOut; i++) {
        State nxt = s; applyMove(nxt, raw[i]);
        int kr, kf;
        if (findKing(nxt, col, kr, kf) && !attacked(nxt, kr, kf, en)) out[valid++] = raw[i];
    }
    return valid;
}

static int evalState(const State& s) {
    int sc = 0;
    for (int r=0;r<8;r++) for (int f=0;f<8;f++) {
        Piece p = s.b[r][f];
        if (p.c) sc += (p.c=='w'?1:-1) * valOf(p.t);
    }
    return sc;
}

static int alphaBeta(State s, int d, int a, int b, int maxTurn) {
    Move ms[256]; int n = genLegal(s, s.turn, ms, 256);
    if (!n) {
        int kr, kf; char en = s.turn=='w'?'b':'w';
        if (findKing(s, s.turn, kr, kf) && attacked(s, kr, kf, en)) return maxTurn ? -999 : 999;
        return 0;
    }
    if (!d) return evalState(s);
    int best = maxTurn ? -1000000 : 1000000;
    for (int i=0;i<n;i++) {
        State nxt = s; applyMove(nxt, ms[i]);
        int v = alphaBeta(nxt, d-1, a, b, !maxTurn);
        if (maxTurn) { if (v>best) best=v; if (best>a) a=best; }
        else         { if (v<best) best=v; if (best<b) b=best; }
        if (b <= a) break;
    }
    return best;
}

static Move pickAiMove() {
    Move ms[256]; int n = genLegal(S, 'b', ms, 256);
    if (lvl == 0) {
        Move noCap[256]; int nc = 0;
        for (int i=0;i<n;i++) if (!S.b[ms[i].tr][ms[i].tf].c && !ms[i].ep) noCap[nc++] = ms[i];
        if (nc && (rand() % 100) < 75) return noCap[rand() % nc];
        return ms[rand() % n];
    }
    int d = (lvl == 1) ? 1 : 2;
    float noise = (lvl == 1) ? 2.6f : 0.4f;
    int bestIdx = 0; float bestScore = -1e9f;
    for (int i=0;i<n;i++) {
        State nxt = S; applyMove(nxt, ms[i]);
        float sc = -alphaBeta(nxt, d-1, -1000000, 1000000, 1) + (((rand()%1000)/1000.0f)-0.5f)*noise;
        if (sc > bestScore) { bestScore = sc; bestIdx = i; }
    }
    return ms[bestIdx];
}

static void resetGame() {
    memset(&S, 0, sizeof(S));
    const char* row = "rnbqkbnr";
    for (int f = 0; f < 8; f++) {
        S.b[0][f] = {'w', row[f]}; S.b[1][f] = {'w', 'p'};
        S.b[6][f] = {'b', 'p'};     S.b[7][f] = {'b', row[f]};
    }
    S.turn = 'w'; S.cast = {1,1,1,1}; S.epR = S.epF = -1;
    selR = selF = -1; promoMode = endGame = animActive = 0;
    lastFr = lastFf = lastTr = lastTf = -1;
    curR = 1; curF = 4;
}

static void startAnim(const Move& m, int isAi) {
    animMove = m; animPiece = S.b[m.fr][m.ff];
    animT = 0.0f; animDur = isAi ? 0.24f : 0.18f;
    animAi = isAi; animActive = 1;
    selR = selF = -1; moveCount = 0;
}

static void finishAnim() {
    lastFr = animMove.fr; lastFf = animMove.ff; lastTr = animMove.tr; lastTf = animMove.tf;
    applyMove(S, animMove);
    Move nextM[256];
    if (!genLegal(S, S.turn, nextM, 256)) { endGame = 1; return; }
    if (S.turn == 'b') startAnim(pickAiMove(), 1);
}

int main() {
    srand(0x505350);
    resetGame();

    sceGuInit();
    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_8888, (void*)0, 512);
    sceGuDispBuffer(480, 272, (void*)0x88000, 512);
    sceGuDepthBuffer((void*)0x110000, 512);
    sceGuOffset(2048 - 240, 2048 - 136);
    sceGuViewport(2048, 2048, 480, 272);
    sceGuScissor(0, 0, 480, 272);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);

    SceCtrlData pad, prev{};
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    const float sq = 34.0f; // 8 * 34 = 272px exatos
    const float bx = 8.0f;  // Tabuleiro a esquerda; painel de dificuldade fora dele

    while (1) {
        sceCtrlReadBufferPositive(&pad, 1);
        unsigned int trig = pad.Buttons & ~prev.Buttons;
        prev = pad;

        if (trig & PSP_CTRL_START) resetGame();
        if (trig & PSP_CTRL_SELECT) lvl = (lvl + 1) % 3;

        if (!animActive) {
            if (endGame) {
                if (trig & PSP_CTRL_CROSS) resetGame();
            } else if (promoMode) {
                static const char prm[4] = {'q','r','b','n'};
                if (trig & PSP_CTRL_LEFT)  promoMode = (promoMode + 2) % 4 + 1;
                if (trig & PSP_CTRL_RIGHT) promoMode = (promoMode % 4) + 1;
                if (trig & PSP_CTRL_CROSS) {
                    Move chosen = moves[0];
                    for (int i=0;i<moveCount;i++) if (moves[i].promo == prm[promoMode-1]) { chosen = moves[i]; break; }
                    promoMode = 0; startAnim(chosen, 0);
                }
            } else if (S.turn == 'w') {
                if (trig & PSP_CTRL_UP)    curR = curR < 7 ? curR + 1 : 7;
                if (trig & PSP_CTRL_DOWN)  curR = curR > 0 ? curR - 1 : 0;
                if (trig & PSP_CTRL_LEFT)  curF = curF > 0 ? curF - 1 : 0;
                if (trig & PSP_CTRL_RIGHT) curF = curF < 7 ? curF + 1 : 7;
                if (trig & PSP_CTRL_CROSS) {
                    int hit = -1;
                    for (int i=0;i<moveCount;i++) if (moves[i].tr==curR && moves[i].tf==curF) { hit = i; break; }
                    if (hit >= 0) {
                        if (moves[hit].promo) promoMode = 1;
                        else startAnim(moves[hit], 0);
                    } else if (S.b[curR][curF].c == 'w') {
                        selR = curR; selF = curF;
                        Move all[256]; int tot = genLegal(S, 'w', all, 256);
                        moveCount = 0;
                        for (int i=0;i<tot;i++) if (all[i].fr==selR && all[i].ff==selF) moves[moveCount++] = all[i];
                    } else { selR = selF = -1; moveCount = 0; }
                }
            }
        } else {
            animT += 1.0f / (60.0f * animDur);
            if (animT >= 1.0f) { animActive = 0; finishAnim(); }
        }

        sceGuStart(GU_DIRECT, list);
        sceGuClearColor(0xff1c1512);
        sceGuClear(GU_COLOR_BUFFER_BIT);

        // Tabuleiro
        for (int r=0;r<8;r++) for (int f=0;f<8;f++) {
            float x = bx + f*sq, y = (7-r)*sq;
            unsigned int col = ((r+f)%2) ? 0xffcbdeeb : 0xff3c312b;
            drawRect(x, y, sq, sq, col);
        }
        if (lastFr >= 0) {
            drawRect(bx + lastFf*sq, (7-lastFr)*sq, sq, sq, 0x4515ccfa);
            drawRect(bx + lastTf*sq, (7-lastTr)*sq, sq, sq, 0x4515ccfa);
        }
        if (selR >= 0) drawRect(bx + selF*sq, (7-selR)*sq, sq, sq, 0x66f8bd38);

        int kr, kf;
        if (findKing(S, S.turn, kr, kf) && attacked(S, kr, kf, S.turn=='w'?'b':'w'))
            drawRect(bx + kf*sq, (7-kr)*sq, sq, sq, 0x884444ef);

        for (int i=0;i<moveCount;i++) {
            float cx = bx + (moves[i].tf + 0.5f)*sq;
            float cy = (7 - moves[i].tr + 0.5f)*sq;
            drawCircle(cx, cy, S.b[moves[i].tr][moves[i].tf].c ? sq*0.30f : sq*0.14f, 0xaa5ec522);
        }

        for (int r=0;r<8;r++) for (int f=0;f<8;f++) {
            if (!S.b[r][f].c) continue;
            if (animActive && animMove.fr==r && animMove.ff==f) continue;
            drawPiece(S.b[r][f], bx + (f+0.5f)*sq, (7-r+0.5f)*sq, sq);
        }

        if (animActive) {
            float t = animT < 0 ? 0 : (animT > 1 ? 1 : animT);
            float e = 1.0f - powf(1.0f - t, 3.0f);
            float x = bx + ((animMove.ff + (animMove.tf - animMove.ff)*e) + 0.5f)*sq;
            float y = (7.0f - (animMove.fr + (animMove.tr - animMove.fr)*e) + 0.5f)*sq;
            drawPiece(animPiece, x, y, sq);
        }

        // Cursor fora da sobreposição de peças
        float cx0 = bx + curF*sq, cy0 = (7-curR)*sq;
        drawLine(cx0, cy0, cx0+sq, cy0, 0xff15ccfa);
        drawLine(cx0, cy0+sq, cx0+sq, cy0+sq, 0xff15ccfa);
        drawLine(cx0, cy0, cx0, cy0+sq, 0xff15ccfa);
        drawLine(cx0+sq, cy0, cx0+sq, cy0+sq, 0xff15ccfa);

        // Painel lateral de dificuldade (totalmente fora do tabuleiro)
        float px = bx + 8*sq + 14.0f;
        drawRect(px, 24.0f, 174.0f, 224.0f, 0xff251e1b);
        for (int i=0;i<3;i++) {
            float ry = 46.0f + i*58.0f;
            unsigned int boxCol = (lvl == i) ? 0xff9e560e : 0xff362d27;
            drawRect(px + 12.0f, ry, 150.0f, 40.0f, boxCol);
            // Barras indicadoras do nivel (0 = 1 barra, 1 = 2 barras, 2 = 3 barras)
            for (int b=0;b<=i;b++) drawRect(px + 24.0f + b*22.0f, ry + 12.0f, 14.0f, 16.0f, 0xfff8fafc);
        }

        if (promoMode) {
            static const char prm[4] = {'q','r','b','n'};
            drawRect(bx, 0, 8*sq, 8*sq, 0x99000000);
            for (int i=0;i<4;i++) {
                float x = bx + (2+i)*sq, y = 3.5f*sq;
                drawRect(x, y, sq, sq, (promoMode-1 == i) ? 0xff9e560e : 0xff30241e);
                drawPiece({'w', prm[i]}, x + sq*0.5f, y + sq*0.5f, sq);
            }
        }
        if (endGame) {
            drawRect(bx, 0, 8*sq, 8*sq, 0x99000000);
            drawCircle(bx + 4*sq, 4*sq, sq*0.48f, 0xffe2e8f0, 24);
            drawCircle(bx + 4*sq, 4*sq, sq*0.33f, 0xff1c1512, 24);
        }

        sceGuFinish();
        sceGuSync(0, 0);
        sceDisplayWaitVblankStart();
        sceGuSwapBuffers();
    }
    return 0;
}
