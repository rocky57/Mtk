#ifndef PD10_WEB_UI_H
#define PD10_WEB_UI_H

/* Modern Bootstrap 5-inspired Dark Glass Web Dashboard & Password Login for Nano Home PD10.
 * Zero external CDN dependencies (100% offline LAN) and strict zero-JS CSP compatible. */

static const char web_bootstrap_css[] =
 ":root{--bg:#0b0f19;--surface:#121826;--surface2:#182135;--border:rgba(255,255,255,.09);"
 "--text:#f1f5f9;--muted:#94a3b8;--primary:#3b82f6;--primary-h:#2563eb;--success:#10b981;"
 "--danger:#ef4444;--warning:#f59e0b;--info:#06b6d4;--radius:14px}"
 "*{box-sizing:border-box}"
 "body{margin:0;background:radial-gradient(circle at 12% 0%,#162447 0%,var(--bg) 52%);"
 "color:var(--text);font:15px/1.5 system-ui,-apple-system,'Segoe UI',Roboto,sans-serif;min-height:100vh}"
 ".navbar{position:sticky;top:0;z-index:20;background:rgba(11,15,25,.88);backdrop-filter:blur(12px);"
 "border-bottom:1px solid var(--border);padding:12px 20px;display:flex;flex-wrap:wrap;align-items:center;"
 "justify-content:space-between;gap:12px}"
 ".brand{display:flex;align-items:center;gap:10px;font-weight:700;font-size:18px;letter-spacing:-.02em;color:#fff;text-decoration:none}"
 ".brand-dot{width:12px;height:12px;border-radius:50%;background:linear-gradient(135deg,#38bdf8,#3b82f6);box-shadow:0 0 12px #3b82f6}"
 ".badge{display:inline-flex;align-items:center;gap:5px;padding:4px 10px;border-radius:999px;font-size:12px;font-weight:600}"
 ".bg-primary{background:rgba(59,130,246,.2);color:#93c5fd;border:1px solid rgba(59,130,246,.35)}"
 ".bg-success{background:rgba(16,185,129,.18);color:#6ee7b7;border:1px solid rgba(16,185,129,.35)}"
 ".bg-warning{background:rgba(245,158,11,.18);color:#fcd34d;border:1px solid rgba(245,158,11,.35)}"
 ".bg-danger{background:rgba(239,68,68,.18);color:#fca5a5;border:1px solid rgba(239,68,68,.35)}"
 ".bg-secondary{background:rgba(148,163,184,.14);color:#cbd5e1;border:1px solid rgba(148,163,184,.25)}"
 ".container{max-width:1120px;margin:0 auto;padding:20px 16px 48px}"
 ".alert{padding:13px 16px;border-radius:12px;margin:0 0 18px;font-weight:500;border:1px solid}"
 ".alert-info{background:rgba(59,130,246,.14);border-color:rgba(59,130,246,.4);color:#dbeafe}"
 ".alert-danger{background:rgba(239,68,68,.14);border-color:rgba(239,68,68,.4);color:#fee2e2}"
 ".tabs-wrap>input[type=radio]{position:absolute;opacity:0;pointer-events:none}"
 ".nav-pills{display:flex;flex-wrap:wrap;gap:8px;background:rgba(18,24,38,.85);padding:8px;border-radius:14px;"
 "border:1px solid var(--border);margin-bottom:20px}"
 ".nav-pills label{margin:0;padding:9px 15px;border-radius:10px;cursor:pointer;font-weight:600;font-size:14px;"
 "color:var(--muted);transition:all .15s ease;user-select:none}"
 ".nav-pills label:hover{color:#fff;background:rgba(255,255,255,.05)}"
 "#t-dash:checked~.nav-pills label[for=t-dash],#t-media:checked~.nav-pills label[for=t-media],"
 "#t-photo:checked~.nav-pills label[for=t-photo],#t-ha:checked~.nav-pills label[for=t-ha],"
 "#t-alarm:checked~.nav-pills label[for=t-alarm],#t-sys:checked~.nav-pills label[for=t-sys],"
 "#t-all:checked~.nav-pills label[for=t-all]{background:var(--primary);color:#fff;box-shadow:0 4px 14px rgba(59,130,246,.35)}"
 ".tab-pane{display:none}"
 "#t-dash:checked~form .pane-dash,#t-media:checked~form .pane-media,"
 "#t-photo:checked~form .pane-photo,#t-ha:checked~form .pane-ha,"
 "#t-alarm:checked~form .pane-alarm,#t-sys:checked~form .pane-sys,"
 "#t-all:checked~form .tab-pane{display:block}"
 ".row{display:grid;grid-template-columns:repeat(auto-fit,minmax(320px,1fr));gap:18px;margin-bottom:18px}"
 ".card{background:linear-gradient(180deg,rgba(24,33,53,.92),rgba(18,24,38,.96));border:1px solid var(--border);"
 "border-radius:var(--radius);overflow:hidden;box-shadow:0 10px 30px rgba(0,0,0,.32);margin-bottom:18px}"
 ".card-header{padding:14px 18px;border-bottom:1px solid var(--border);display:flex;align-items:center;"
 "justify-content:space-between;gap:10px;background:rgba(255,255,255,.02)}"
 ".card-header h2{margin:0;font-size:16px;font-weight:700;color:#fff}"
 ".card-body{padding:18px}"
 ".form-label,label{display:block;margin:10px 0 12px;font-size:13px;font-weight:600;color:#cbd5e1}"
 "input[type=text],input[type=password],input[type=number],input:not([type]){display:block;width:100%;margin-top:6px;"
 "padding:10px 12px;border-radius:10px;border:1px solid rgba(148,163,184,.25);background:#0c1220;color:#f8fafc;"
 "font-size:14px;outline:none;transition:border-color .15s,box-shadow .15s}"
 "input:focus{border-color:var(--primary);box-shadow:0 0 0 3px rgba(59,130,246,.22)}"
 ".btn-row{display:flex;flex-wrap:wrap;gap:8px;margin-top:12px}"
 "button,.btn{display:inline-flex;align-items:center;justify-content:center;gap:6px;padding:9px 15px;"
 "border-radius:10px;border:1px solid transparent;font-size:13px;font-weight:600;cursor:pointer;"
 "background:var(--primary);color:#fff;text-decoration:none;transition:transform .08s,background .15s}"
 "button:hover,.btn:hover{background:var(--primary-h)}"
 "button:active{transform:translateY(1px)}"
 "button.btn-success{background:var(--success);color:#042f2e}"
 "button.btn-danger{background:rgba(239,68,68,.18);border-color:rgba(239,68,68,.45);color:#fecaca}"
 "button.btn-danger:hover{background:var(--danger);color:#fff}"
 "button.btn-outline{background:rgba(255,255,255,.04);border-color:rgba(148,163,184,.3);color:#e2e8f0}"
 "button.btn-outline:hover{background:rgba(255,255,255,.1)}"
 "button:disabled{background:rgba(148,163,184,.12);border-color:rgba(148,163,184,.15);color:#64748b;cursor:not-allowed;opacity:1}"
 "pre{background:#090d16;border:1px solid var(--border);border-radius:10px;padding:12px;margin:8px 0 12px;"
 "font:12.5px/1.45 ui-monospace,SFMono-Regular,Menlo,monospace;color:#cbd5e1;white-space:pre-wrap;overflow-wrap:anywhere;max-height:260px;overflow:auto}"
 ".small{font-size:12.5px;color:var(--muted);margin:6px 0}"
 "a{color:#60a5fa;text-decoration:none}a:hover{text-decoration:underline}"
 ".savebar{position:sticky;bottom:14px;z-index:15;background:rgba(15,23,42,.92);backdrop-filter:blur(12px);"
 "border:1px solid rgba(59,130,246,.35);border-radius:14px;padding:12px 16px;display:flex;flex-wrap:wrap;"
 "align-items:center;justify-content:space-between;gap:10px;box-shadow:0 12px 32px rgba(0,0,0,.5)}"
 ".vault-grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(160px,1fr));gap:10px;margin:12px 0}"
 ".vault-item{background:#0c1220;border:1px solid var(--border);border-radius:10px;padding:10px 12px;font-size:13px}"
 ".login-wrap{min-height:100vh;display:flex;align-items:center;justify-content:center;padding:20px}"
 ".login-card{width:100%;max-width:420px}";

static void web_btn(FILE *f, const char *name, const char *title, const char *cls) {
 fprintf(f, "<button class=\"%s\" name=action value=\"%s\">%s</button>", cls, name, title);
}

static void web_login_page(int fd, int code, const char *notice, int has_custom_pass) {
 int x = dup(fd);
 if (x < 0) return;
 FILE *f = fdopen(x, "w");
 if (!f) { close(x); return; }
 fprintf(f, "HTTP/1.1 %d %s\r\n", code, code == 200 ? "OK" : code == 429 ? "Too Many Requests" : "Unauthorized");
 fputs("Connection: close\r\nCache-Control: no-store\r\nContent-Type: text/html; charset=utf-8\r\n"
       "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; form-action 'self'; frame-ancestors 'none'\r\n"
       "X-Content-Type-Options: nosniff\r\n\r\n"
       "<!doctype html><html lang=pl><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
       "<title>Logowanie — Nano Home PD10</title><style>", f);
 fputs(web_bootstrap_css, f);
 fputs("</style><div class=login-wrap><div class='card login-card'><div class=card-header>"
       "<span class=brand><span class=brand-dot></span>Nano Home ", f);
 escape_html(f, runtime_version);
 fputs("</span><span class='badge bg-primary'>LAN</span></div><div class=card-body>", f);
 if (notice) {
  fputs("<div class='alert alert-danger' role=status>", f);
  escape_html(f, notice);
  fputs("</div>", f);
 }
 fputs("<p class=small>", f);
 fputs(has_custom_pass
       ? "Wpisz ustawione hasło administratora (albo PIN z ekranu tabletu jako dostęp awaryjny)."
       : "Wpisz PIN wyświetlony na ekranie tabletu (po zalogowaniu możesz ustawić własne stałe hasło).", f);
 fputs("</p><form method=post action=/login>"
       "<label>Hasło lub PIN<input type=password name=\"password\" maxlength=\"64\" autocomplete=current-password autofocus required></label>"
       "<div class=btn-row><button type=submit style='width:100%;padding:11px'>Zaloguj się do panelu</button></div>"
       "</form><p class=small style='margin-top:14px'>Dostęp wyłącznie w lokalnej sieci Wi-Fi. Sesja chroniona ciasteczkiem HttpOnly.</p>"
       "</div></div></div></html>", f);
 fclose(f);
}

#endif
