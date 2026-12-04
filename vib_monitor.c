/* Motor/bearing vibration monitor: gem5 SE-mode workload and detection test.
 * Usage: ./vib_monitor eval                 detection performance
 *        ./vib_monitor none|td|full [N]     gem5 workload on N windows
 * All signals are SYNTHETIC. Signal parameters are modelling assumptions. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>

#define N      1024
#define FS     10240.0              /* Hz, bin width 10 Hz */
#define DF     (FS / N)
#define PI     3.14159265358979323846
#define BPFO_X 3.5848               /* outer-race order, 6205-type bearing */
#define F_RES  3000.0               /* assumed structural resonance, Hz */
#define DECAY  800.0                /* assumed impulse decay, 1/s */
#define ENV_LO 2000.0
#define ENV_HI 4000.0
#define MIN_RPM 1200.0
#define N_CAL  500                  /* healthy windows used to set limits */
#define N_TEST 500                  /* test windows per class */

typedef enum { NORMAL_C, IMBAL_C, BEARING_C, BOTH_C, NCLASS } Cond;
typedef struct { double rms, peak, crest, kurt, low_e, high_e, env; } Feat;

static double hann[N], tw_re[N/2], tw_im[N/2];

/* ---------- reproducible random numbers ---------- */
static uint64_t rng = 1;
static double urand(void)
{
    rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17;
    return (double)(rng >> 11) / 9007199254740992.0;
}
static double uni(double a, double b) { return a + (b - a) * urand(); }
static double gauss(void)
{
    double u = urand() + 1e-12, v = urand();
    return sqrt(-2.0 * log(u)) * cos(2 * PI * v);
}

/* ---------- synthetic signal (units: g) ---------- */
static void make_signal(double *x, Cond c, double rpm)
{
    double fr = rpm / 60.0;
    double a1 = uni(0.10, 0.20), a2 = uni(0.02, 0.06);
    double p1 = uni(0, 2*PI), p2 = uni(0, 2*PI), sig = uni(0.05, 0.15);
    int imb = (c == IMBAL_C || c == BOTH_C);
    int brg = (c == BEARING_C || c == BOTH_C);

    if (imb) a1 += uni(0.15, 0.70);             /* imbalance acts at 1x */
    for (int n = 0; n < N; n++) {
        double t = n / FS;
        x[n] = a1 * sin(2*PI*fr*t + p1) + a2 * sin(4*PI*fr*t + p2)
             + sig * gauss();
    }
    if (brg) {                  /* periodic impulses with random slip */
        double T = 1.0 / (BPFO_X * fr), amp = uni(0.15, 1.0);
        for (double tk = urand() * T; tk < N / FS;
             tk += T * (1.0 + 0.01 * gauss())) {
            double a = amp * (1.0 + 0.1 * gauss());
            for (int n = (int)ceil(tk * FS); n < N; n++) {
                double d = n / FS - tk;
                if (d > 0.008) break;
                x[n] += a * exp(-DECAY * d) * sin(2*PI*F_RES*d);
            }
        }
    }
}

/* ---------- radix-2 FFT; inv = 1 gives the unscaled inverse ---------- */
static void init_tables(void)
{
    for (int n = 0; n < N; n++) hann[n] = 0.5 - 0.5 * cos(2*PI*n / N);
    for (int k = 0; k < N/2; k++) {
        tw_re[k] = cos(2*PI*k / N);
        tw_im[k] = -sin(2*PI*k / N);
    }
}
static void fft(double *re, double *im, int inv)
{
    for (int i = 1, j = 0; i < N; i++) {
        int bit = N >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j |= bit;
        if (i < j) {
            double t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }
    for (int len = 2; len <= N; len <<= 1) {
        int half = len / 2, step = N / len;
        for (int i = 0; i < N; i += len)
            for (int k = 0; k < half; k++) {
                double wr = tw_re[k*step];
                double wi = inv ? -tw_im[k*step] : tw_im[k*step];
                int a = i + k, b = a + half;
                double tr = re[b]*wr - im[b]*wi, ti = re[b]*wi + im[b]*wr;
                re[b] = re[a] - tr; im[b] = im[a] - ti;
                re[a] += tr;        im[a] += ti;
            }
    }
}

/* ---------- features ---------- */
static void time_features(double *x, Feat *f)   /* also removes DC */
{
    double mean = 0, s2 = 0, peak = 0;
    for (int n = 0; n < N; n++) mean += x[n];
    mean /= N;
    for (int n = 0; n < N; n++) {
        x[n] -= mean;
        double q = x[n] * x[n];
        s2 += q;
        if (fabs(x[n]) > peak) peak = fabs(x[n]);
    }
    f->rms = sqrt(s2 / N); f->peak = peak; f->crest = peak / f->rms;
}
static void full_features(double *x, double rpm, Feat *f)
{
    static double re[N], im[N];
    double m2 = 0, m4 = 0, fr = rpm / 60.0;

    time_features(x, f);
    for (int n = 0; n < N; n++) {
        double q = x[n] * x[n]; m2 += q; m4 += q * q;
    }
    m2 /= N; m4 /= N;
    f->kurt = m4 / (m2 * m2);

    /* windowed spectrum -> band energies (mean-square, g^2) */
    for (int n = 0; n < N; n++) { re[n] = x[n] * hann[n]; im[n] = 0; }
    fft(re, im, 0);
    double scale = 2.0 / (N * (0.375 * N));      /* sum(w^2) = 0.375 N */
    int k1 = (int)lround(fr / DF);
    f->low_e = f->high_e = 0;
    for (int k = 1; k < N/2; k++) {
        double p = scale * (re[k]*re[k] + im[k]*im[k]);
        if (k >= k1 - 1 && k <= k1 + 1) f->low_e += p;          /* 1x */
        if (k * DF >= ENV_LO && k * DF <= ENV_HI) f->high_e += p;
    }

    /* envelope analysis: band-pass and analytic signal via FFT */
    for (int n = 0; n < N; n++) { re[n] = x[n]; im[n] = 0; }
    fft(re, im, 0);
    for (int k = 0; k < N; k++) {
        int keep = (k < N/2 && k*DF >= ENV_LO && k*DF <= ENV_HI);
        re[k] = keep ? 2 * re[k] : 0;
        im[k] = keep ? 2 * im[k] : 0;
    }
    fft(re, im, 1);
    double mean = 0;
    for (int n = 0; n < N; n++) {
        re[n] = sqrt(re[n]*re[n] + im[n]*im[n]) / N;
        mean += re[n];
    }
    mean /= N;
    for (int n = 0; n < N; n++) { re[n] = (re[n] - mean)*hann[n]; im[n] = 0; }
    fft(re, im, 0);
    /* share of 20-500 Hz envelope energy at BPFO and 2*BPFO (+-1 bin) */
    double hit = 0, tot = 0;
    int d1 = (int)lround(BPFO_X*fr / DF), d2 = (int)lround(2*BPFO_X*fr / DF);
    for (int k = 2; k <= 50; k++) {
        double p = re[k]*re[k] + im[k]*im[k];
        tot += p;
        if (abs(k - d1) <= 1 || abs(k - d2) <= 1) hit += p;
    }
    f->env = hit / tot;
}

/* ---------- limits, fault score, state machine ---------- */
typedef struct { double rms, crest, kurt, low_e, env; } Limits;

static int cmp(const void *a, const void *b)
{
    double d = *(const double*)a - *(const double*)b;
    return (d > 0) - (d < 0);
}
static double p995(double *v)     /* 99.5th percentile of healthy data */
{
    qsort(v, N_CAL, sizeof *v, cmp);
    return v[(int)(0.995 * (N_CAL - 1))];
}
static double fault_score(const Feat *f, const Limits *L)
{
    double s = f->low_e / L->low_e, a = f->kurt / L->kurt, b = f->env / L->env;
    if (a > s) s = a;
    return b > s ? b : s;
}
typedef enum { MOTOR_OFF, MOTOR_STARTUP, NORMAL_STATE, WARNING_STATE,
               FAULT_LATCHED } State;
/* WARNING when score >= 1; latch after 3 consecutive such windows. */
static State step(State s, double rpm, double score, int ack, int *count)
{
    if (s == FAULT_LATCHED && !ack) return s;
    if (ack) *count = 0;
    if (rpm <= 0)      { *count = 0; return MOTOR_OFF; }
    if (rpm < MIN_RPM) { *count = 0; return MOTOR_STARTUP; }
    if (score < 1.0)   { *count = 0; return NORMAL_STATE; }
    return (++*count >= 3) ? FAULT_LATCHED : WARNING_STATE;
}

/* ---------- detection evaluation ---------- */
static void evaluate(void)
{
    static double x[N], r[N_CAL], c[N_CAL], k[N_CAL], l[N_CAL], e[N_CAL];
    static const char *name[NCLASS] =
        { "normal", "imbalance", "bearing", "both" };
    Feat f; Limits L;

    rng = 12345;                              /* calibration seed */
    for (int i = 0; i < N_CAL; i++) {
        double rpm = uni(1440, 1560);
        make_signal(x, NORMAL_C, rpm);
        full_features(x, rpm, &f);
        r[i] = f.rms; c[i] = f.crest; k[i] = f.kurt;
        l[i] = f.low_e; e[i] = f.env;
    }
    L.rms = p995(r); L.crest = p995(c); L.kurt = p995(k);
    L.low_e = p995(l); L.env = p995(e);
    printf("LIMITS rms=%.4f crest=%.4f kurt=%.4f low_e=%.5f env=%.4f\n",
           L.rms, L.crest, L.kurt, L.low_e, L.env);

    FILE *csv = fopen("features.csv", "w");
    if (csv) fprintf(csv, "class,rpm,rms,peak,crest,kurt,low_e,high_e,env,score\n");
    /* m[detector][class][predicted], predicted bit0=imbalance bit1=bearing */
    int m[2][NCLASS][4] = {{{0}}};
    rng = 987654321;                          /* independent test seed */
    for (int cls = 0; cls < NCLASS; cls++)
        for (int i = 0; i < N_TEST; i++) {
            double rpm = uni(1440, 1560);
            make_signal(x, (Cond)cls, rpm);
            full_features(x, rpm, &f);
            int td = (f.rms > L.rms) | ((f.crest > L.crest) << 1);
            int fu = (f.low_e > L.low_e) |
                     ((f.kurt > L.kurt || f.env > L.env) << 1);
            m[0][cls][td]++; m[1][cls][fu]++;
            if (csv) fprintf(csv, "%s,%.1f,%.5f,%.5f,%.4f,%.4f,%.6f,%.6f,%.4f,%.4f\n",
                name[cls], rpm, f.rms, f.peak, f.crest, f.kurt,
                f.low_e, f.high_e, f.env, fault_score(&f, &L));
        }
    if (csv) fclose(csv);

    for (int d = 0; d < 2; d++) {
        printf("\n== %s detector ==\n", d ? "FULL" : "TIME-DOMAIN");
        printf("%-10s %7s %7s %7s %7s\n", "true\\pred",
               "normal", "imbal", "bearing", "both");
        int ok = 0;
        for (int cls = 0; cls < NCLASS; cls++) {
            printf("%-10s", name[cls]);
            for (int p = 0; p < 4; p++) printf(" %7d", m[d][cls][p]);
            printf("\n");
            ok += m[d][cls][cls];
        }
        printf("accuracy %.2f%%, false-alarm rate %.2f%%\n",
               100.0 * ok / (NCLASS * N_TEST),
               100.0 * (N_TEST - m[d][0][0]) / N_TEST);
        for (int bit = 0; bit < 2; bit++) {
            int tp = 0, fp = 0, fn = 0;
            for (int cls = 0; cls < NCLASS; cls++)
                for (int p = 0; p < 4; p++) {
                    int t = (cls >> bit) & 1, q = (p >> bit) & 1;
                    if (t && q) tp += m[d][cls][p];
                    if (!t && q) fp += m[d][cls][p];
                    if (t && !q) fn += m[d][cls][p];
                }
            printf("%-9s precision %.2f%% recall %.2f%%\n",
                   bit ? "bearing" : "imbalance",
                   tp + fp ? 100.0*tp/(tp+fp) : 0.0, 100.0*tp/(tp+fn));
        }
    }

    /* state machine trace: off, startup, healthy, faulty, ack, healthy */
    static const char *sn[] = { "OFF", "STARTUP", "NORMAL", "WARNING", "LATCHED" };
    State s = MOTOR_OFF; int count = 0;
    printf("\n== state trace ==\nwin   rpm  true       score  state\n");
    rng = 2026;
    for (int w = 0; w < 14; w++) {
        double rpm = w == 0 ? 0 : w == 1 ? 600 : 1500;
        Cond cls = (w >= 5 && w < 10) ? BOTH_C : NORMAL_C;
        double score = 0;
        if (rpm >= MIN_RPM) {
            make_signal(x, cls, rpm);
            full_features(x, rpm, &f);
            score = fault_score(&f, &L);
        }
        s = step(s, rpm, score, w == 11, &count);
        printf("%3d %5.0f  %-9s %6.2f  %s\n", w, rpm, name[cls], score, sn[s]);
    }
}

/* ---------- gem5 workload ---------- */
static void workload(const char *mode, int windows)
{
    static double x[N];
    Feat f = {0};
    double check = 0;
    rng = 555;
    for (int i = 0; i < windows; i++) {
        double rpm = uni(1440, 1560);
        make_signal(x, (Cond)(i % NCLASS), rpm);
        if (!strcmp(mode, "td"))        time_features(x, &f);
        else if (!strcmp(mode, "full")) full_features(x, rpm, &f);
        else                            f.rms = x[i % N];
        check += f.rms + f.peak + f.crest + f.kurt + f.low_e + f.env;
    }
    printf("mode=%s windows=%d checksum=%.6f\n", mode, windows, check);
}

int main(int argc, char **argv)
{
    init_tables();
    if (argc >= 2 && !strcmp(argv[1], "eval")) { evaluate(); return 0; }
    if (argc >= 2 && (!strcmp(argv[1], "none") || !strcmp(argv[1], "td") ||
                      !strcmp(argv[1], "full"))) {
        int w = argc > 2 ? atoi(argv[2]) : 20;
        if (w > 0) { workload(argv[1], w); return 0; }
    }
    fprintf(stderr, "usage: %s eval | none|td|full [windows]\n", argv[0]);
    return 1;
}
