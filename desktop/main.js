const { app, BrowserWindow, ipcMain, shell, session } = require("electron");
const fs = require("fs");
const path = require("path");
const os = require("os");
const https = require("https");
const { spawn } = require("child_process");
const { pathToFileURL } = require("url");

// High-FPS WebGPU & zero-throttling Chromium switches before app ready
app.commandLine.appendSwitch("enable-unsafe-webgpu");
app.commandLine.appendSwitch("force-high-performance-gpu");
app.commandLine.appendSwitch("disable-frame-rate-limit");
app.commandLine.appendSwitch("disable-gpu-vsync");
app.commandLine.appendSwitch("disable-background-timer-throttling");
app.commandLine.appendSwitch("disable-renderer-backgrounding");
app.commandLine.appendSwitch("disable-backgrounding-occluded-windows");
app.commandLine.appendSwitch("autoplay-policy", "no-user-gesture-required");
app.commandLine.appendSwitch("disk-cache-size", "2147483648");
app.commandLine.appendSwitch("media-cache-size", "536870912");
if (process.platform === "linux") {
    app.commandLine.appendSwitch("enable-features", "Vulkan");
    app.commandLine.appendSwitch("ignore-gpu-blocklist");
}

const SUPPORTED_LANGS = new Set(["en", "es", "pt", "fr", "de", "pl", "ru", "ar", "ja", "ko"]);
const STAGED_DIR = path.join(__dirname, "staged_assets");
const GAME_URL = "https://fortwebgame.net/";
const DISCORD_URL = "https://discord.gg/7QQGQ27RwZ";

let config = { version: app.getVersion(), githubRepo: "businesskinexdev/FortWebLauncher", customUrl: "" };
try {
    const rawCfg = fs.readFileSync(path.join(STAGED_DIR, "config.json"), "utf8");
    config = { ...config, ...JSON.parse(rawCfg) };
} catch {}

let launcherWin = null;
let gameWin = null;
let prewarmWin = null;
let lastUpdate = null;
let settings = { language: "en", hideAfterLaunch: false, musicVolume: 0.18 };
let cachedTranslations = null;

function dataDir() {
    const dir = app.getPath("userData");
    fs.mkdirSync(dir, { recursive: true });
    return dir;
}

function readJsonFile(filePath) {
    try { return JSON.parse(fs.readFileSync(filePath, "utf8")); } catch { return null; }
}

function writeFileAtomic(filePath, content) {
    const tmp = filePath + ".tmp";
    fs.writeFileSync(tmp, content, "utf8");
    fs.renameSync(tmp, filePath);
}

function loadSettings() {
    const saved = readJsonFile(path.join(dataDir(), "settings.json"));
    if (!saved || typeof saved !== "object") return;
    if (SUPPORTED_LANGS.has(saved.language)) settings.language = saved.language;
    if (typeof saved.hideAfterLaunch === "boolean") settings.hideAfterLaunch = saved.hideAfterLaunch;
    if (typeof saved.musicVolume === "number") {
        settings.musicVolume = Math.max(0, Math.min(1, saved.musicVolume));
    }
}

function saveSettings() {
    writeFileAtomic(path.join(dataDir(), "settings.json"), JSON.stringify(settings, null, 2) + "\n");
}

function loadTranslationsAll() {
    if (cachedTranslations) return cachedTranslations;
    const extPath = path.join(path.dirname(app.getPath("exe")), "game_translations.json");
    const pakPath = path.join(STAGED_DIR, "game_translations.json");
    const src = fs.existsSync(extPath) ? extPath : pakPath;
    cachedTranslations = readJsonFile(src) || {};
    return cachedTranslations;
}

function getLangBundle(lang) {
    if (!lang || lang === "en") return null;
    const all = loadTranslationsAll();
    return all[lang] || null;
}

function findStagedAssetUrl(candidates) {
    for (const name of candidates) {
        const p = path.join(STAGED_DIR, name);
        if (fs.existsSync(p)) return pathToFileURL(p).toString();
    }
    return "";
}

function findMusicUrl() {
    const exeDir = path.dirname(app.getPath("exe"));
    const candidates = ["music.mp3", "music.wav", "music.m4a", "music.ogg", "music.flac"];
    for (const name of candidates) {
        const ext = path.join(exeDir, name);
        if (fs.existsSync(ext)) return pathToFileURL(ext).toString();
    }
    return findStagedAssetUrl(candidates);
}

function sendToLauncher(payload) {
    if (launcherWin && !launcherWin.isDestroyed()) {
        launcherWin.webContents.send("launcher:event", payload);
    }
}

// ---------- HTTPS helpers ----------
function parseSemver(raw) {
    const s = String(raw || "").replace(/^[vV]/, "");
    const parts = s.split(".").map((n) => parseInt(n, 10) || 0);
    return [parts[0] || 0, parts[1] || 0, parts[2] || 0];
}

function isNewer(remote, local) {
    const a = parseSemver(remote);
    const b = parseSemver(local);
    for (let i = 0; i < 3; ++i) {
        if (a[i] !== b[i]) return a[i] > b[i];
    }
    return false;
}

function httpsGetJson(url, maxRedirects = 5) {
    return new Promise((resolve, reject) => {
        const req = https.get(
            url,
            {
                headers: {
                    "User-Agent": `FortWebLauncher/${config.version}`,
                    "Accept": "application/vnd.github+json, application/json",
                    "Cache-Control": "no-cache"
                },
                timeout: 8000
            },
            (res) => {
                if (res.statusCode >= 300 && res.statusCode < 400 && res.headers.location && maxRedirects > 0) {
                    res.resume();
                    return resolve(httpsGetJson(res.headers.location, maxRedirects - 1));
                }
                let body = "";
                res.setEncoding("utf8");
                res.on("data", (chunk) => { body += chunk; });
                res.on("end", () => resolve({ status: res.statusCode, body }));
            }
        );
        req.on("timeout", () => { req.destroy(new Error("Request timed out")); });
        req.on("error", reject);
    });
}

function pingFortWeb() {
    return new Promise((resolve) => {
        const start = Date.now();
        const req = https.get(
            GAME_URL,
            {
                headers: { "User-Agent": "Mozilla/5.0 Chrome/156.0.0.0 Safari/537.36" },
                timeout: 4500
            },
            (res) => {
                const server = String(res.headers["server"] || "").toLowerCase();
                const hasCf = server.includes("cloudflare") || Boolean(res.headers["cf-ray"]);
                const online = hasCf && res.statusCode >= 200 && res.statusCode < 500;
                const ping = online ? (Date.now() - start) : -1;
                res.resume();
                resolve({ online, ping });
            }
        );
        req.on("timeout", () => { req.destroy(); resolve({ online: false, ping: -1 }); });
        req.on("error", () => resolve({ online: false, ping: -1 }));
    });
}

function cleanReleaseNotes(raw) {
    return String(raw || "").replace(/\r/g, "").replace(/\*\*/g, "").trim();
}

function pickPlatformAsset(assets) {
    if (!Array.isArray(assets)) return null;
    const lowerUrls = assets.map((a) => ({
        url: String(a.browser_download_url || ""),
        lower: String(a.browser_download_url || "").toLowerCase(),
        size: Number(a.size) || 0
    }));

    if (process.platform === "darwin") {
        const archTag = process.arch === "arm64" ? "arm64" : "x64";
        return (
            lowerUrls.find((a) => a.lower.endsWith(`macos-${archTag}.dmg`)) ||
            lowerUrls.find((a) => a.lower.endsWith(".dmg")) ||
            null
        );
    }
    if (process.platform === "linux") {
        return lowerUrls.find((a) => a.lower.endsWith(".appimage")) || null;
    }
    return lowerUrls.find((a) => a.lower.endsWith("setup.exe")) || null;
}

async function checkForUpdates(manual) {
    if (manual) sendToLauncher({ type: "updateStatus", state: "checking" });
    if (!config.githubRepo) {
        if (manual) sendToLauncher({ type: "updateStatus", state: "not_configured" });
        return;
    }
    try {
        const apiUrl = `https://api.github.com/repos/${config.githubRepo}/releases/latest`;
        const { status, body } = await httpsGetJson(apiUrl);
        if (status < 200 || status >= 300) {
            if (manual) {
                sendToLauncher({
                    type: "updateStatus",
                    state: "error",
                    message: status === 404 ? "No releases published yet." : "Could not reach GitHub Releases."
                });
            }
            return;
        }
        const data = JSON.parse(body);
        const latestVer = String(data.tag_name || "").replace(/^[vV]/, "");
        const asset = pickPlatformAsset(data.assets);
        if (!latestVer || !asset) {
            if (manual) {
                sendToLauncher({
                    type: "updateStatus",
                    state: "error",
                    message: "Release is missing an installer for this OS."
                });
            }
            return;
        }
        const available = isNewer(latestVer, config.version);
        lastUpdate = {
            version: latestVer,
            title: String(data.name || ""),
            notes: cleanReleaseNotes(data.body),
            url: asset.url,
            size: asset.size,
            available
        };
        if (available) {
            sendToLauncher({ type: "updateStatus", state: "available", ...lastUpdate });
        } else if (manual) {
            sendToLauncher({ type: "updateStatus", state: "up_to_date", version: config.version });
        }
    } catch {
        if (manual) {
            sendToLauncher({ type: "updateStatus", state: "error", message: "Could not reach GitHub Releases." });
        }
    }
}

function downloadFileWithProgress(url, destPath, onProgress, maxRedirects = 6) {
    return new Promise((resolve, reject) => {
        const req = https.get(
            url,
            { headers: { "User-Agent": `FortWebLauncher/${config.version}` }, timeout: 25000 },
            (res) => {
                if (res.statusCode >= 300 && res.statusCode < 400 && res.headers.location && maxRedirects > 0) {
                    res.resume();
                    return resolve(downloadFileWithProgress(res.headers.location, destPath, onProgress, maxRedirects - 1));
                }
                if (res.statusCode < 200 || res.statusCode >= 300) {
                    res.resume();
                    return reject(new Error(`HTTP ${res.statusCode}`));
                }
                const total = parseInt(res.headers["content-length"] || "0", 10);
                let received = 0;
                let lastPct = -1;
                const out = fs.createWriteStream(destPath);
                res.on("data", (chunk) => {
                    received += chunk.length;
                    if (total > 0) {
                        const pct = Math.min(100, Math.floor((received * 100) / total));
                        if (pct !== lastPct) { lastPct = pct; onProgress(pct); }
                    }
                });
                res.pipe(out);
                out.on("finish", () => { out.close(() => { onProgress(100); resolve(); }); });
                out.on("error", (err) => { fs.rmSync(destPath, { force: true }); reject(err); });
            }
        );
        req.on("timeout", () => req.destroy(new Error("Download timed out")));
        req.on("error", reject);
    });
}

async function installUpdate() {
    if (!lastUpdate || !lastUpdate.url) return;
    sendToLauncher({ type: "updateStatus", state: "downloading", progress: 0 });

    const filename = path.basename(new URL(lastUpdate.url).pathname) || "FortWeb-Update";
    const dest = path.join(os.tmpdir(), `fortweb_update_${Date.now()}_${filename}`);

    try {
        await downloadFileWithProgress(lastUpdate.url, dest, (pct) => {
            sendToLauncher({ type: "updateStatus", state: "downloading", progress: pct });
        });

        // Seamless in-place replacement for Linux AppImage
        if (process.platform === "linux" && process.env.APPIMAGE) {
            const currentAppImage = process.env.APPIMAGE;
            fs.chmodSync(dest, 0o755);
            try {
                fs.renameSync(dest, currentAppImage);
            } catch {
                fs.copyFileSync(dest, currentAppImage);
                fs.chmodSync(currentAppImage, 0o755);
                fs.rmSync(dest, { force: true });
            }
            const child = spawn(currentAppImage, [], { detached: true, stdio: "ignore" });
            child.unref();
            app.quit();
            return;
        }

        // macOS DMG (or non-AppImage Linux): open downloaded installer directly
        await shell.openPath(dest);
        sendToLauncher({ type: "updateStatus", state: "available", ...lastUpdate });
    } catch (err) {
        sendToLauncher({
            type: "updateStatus",
            state: "error",
            message: `Download failed: ${err.message || err}`
        });
    }
}

// ---------- Pre-warmed dedicated WebGPU game window ----------
function createGameWindow(hiddenPrewarm) {
    const win = new BrowserWindow({
        width: 1280,
        height: 720,
        backgroundColor: "#000000",
        title: "FortWeb",
        autoHideMenuBar: true,
        show: !hiddenPrewarm,
        webPreferences: {
            partition: "persist:fortweb",
            preload: path.join(__dirname, "game-preload.js"),
            contextIsolation: false,
            nodeIntegration: false,
            backgroundThrottling: false
        }
    });

    win.webContents.setWindowOpenHandler(({ url }) => {
        shell.openExternal(url);
        return { action: "deny" };
    });

    win.webContents.on("before-input-event", (event, input) => {
        if (input.type !== "keyDown") return;
        const isF11 = input.key === "F11";
        const isAltEnter = input.key === "Enter" && input.alt;
        if (isF11 || isAltEnter) {
            win.setFullScreen(!win.isFullScreen());
            event.preventDefault();
        }
    });

    win.on("closed", () => {
        if (gameWin === win) {
            gameWin = null;
            sendToLauncher({ type: "clientState", running: false });
            if (launcherWin && !launcherWin.isDestroyed()) {
                if (settings.hideAfterLaunch) {
                    launcherWin.show();
                    launcherWin.focus();
                }
            }
            setTimeout(() => prewarmGameWindow(), 900);
        }
        if (prewarmWin === win) prewarmWin = null;
    });

    return win;
}

function prewarmGameWindow() {
    if (gameWin || prewarmWin || !launcherWin || launcherWin.isDestroyed()) return;
    prewarmWin = createGameWindow(true);
    prewarmWin.loadURL("about:blank").catch(() => {});
}

function launchGame() {
    if (gameWin && !gameWin.isDestroyed()) {
        gameWin.show();
        gameWin.focus();
        return;
    }

    if (prewarmWin && !prewarmWin.isDestroyed()) {
        gameWin = prewarmWin;
        prewarmWin = null;
    } else {
        gameWin = createGameWindow(false);
    }

    sendToLauncher({ type: "clientState", running: true });
    if (settings.hideAfterLaunch && launcherWin && !launcherWin.isDestroyed()) {
        launcherWin.hide();
    }

    gameWin.show();
    gameWin.focus();
    gameWin.loadURL(GAME_URL).catch(() => {});
}

function createLauncherWindow() {
    launcherWin = new BrowserWindow({
        width: 1024,
        height: 620,
        minWidth: 900,
        minHeight: 580,
        frame: false,
        backgroundColor: "#1e1e1e",
        show: false,
        webPreferences: {
            preload: path.join(__dirname, "preload.js"),
            contextIsolation: true,
            nodeIntegration: false
        }
    });

    launcherWin.once("ready-to-show", () => {
        launcherWin.show();
        setTimeout(() => prewarmGameWindow(), 350);
    });

    launcherWin.on("focus", () => sendToLauncher({ type: "focusState", focused: true }));
    launcherWin.on("blur", () => sendToLauncher({ type: "focusState", focused: false }));
    launcherWin.on("minimize", () => sendToLauncher({ type: "focusState", focused: false }));
    launcherWin.on("restore", () => sendToLauncher({ type: "focusState", focused: true }));
    launcherWin.on("maximize", () => sendToLauncher({ type: "windowState", maximized: true }));
    launcherWin.on("unmaximize", () => sendToLauncher({ type: "windowState", maximized: false }));

    launcherWin.on("closed", () => {
        launcherWin = null;
        if (prewarmWin && !prewarmWin.isDestroyed()) prewarmWin.destroy();
    });

    launcherWin.loadFile(path.join(__dirname, "renderer", "index.html"));
}

// ---------- IPC handlers ----------
ipcMain.on("game:getBootData", (event) => {
    const dir = dataDir();
    let prefsBackup = "";
    let pendingPatch = "";
    try { prefsBackup = fs.readFileSync(path.join(dir, "prefs_backup.json"), "utf8"); } catch {}
    try { pendingPatch = fs.readFileSync(path.join(dir, "pending_prefs.json"), "utf8"); } catch {}
    event.returnValue = {
        lang: settings.language,
        translationBundle: getLangBundle(settings.language),
        prefsBackup,
        pendingPatch
    };
});

ipcMain.on("game:prefsApplied", () => {
    fs.rmSync(path.join(dataDir(), "pending_prefs.json"), { force: true });
});

ipcMain.on("game:prefsBackup", (_ev, raw) => {
    writeFileAtomic(path.join(dataDir(), "prefs_backup.json"), raw);
});

ipcMain.on("game:storageUpdate", (_ev, raw) => {
    writeFileAtomic(path.join(dataDir(), "game_storage.json"), raw);
    try { sendToLauncher({ type: "gameStorage", data: JSON.parse(raw) }); } catch {}
});

ipcMain.handle("launcher:ready", async () => {
    const storage = readJsonFile(path.join(dataDir(), "game_storage.json"));
    const initPayload = {
        version: config.version,
        platform: process.platform,
        username: os.userInfo().username || "Player",
        language: settings.language,
        hideAfterLaunch: settings.hideAfterLaunch,
        musicVolume: settings.musicVolume,
        running: Boolean(gameWin && !gameWin.isDestroyed()),
        maximized: Boolean(launcherWin && launcherWin.isMaximized()),
        storage,
        assets: {
            background: findStagedAssetUrl(["background.jpg", "background.jpeg", "background.png", "background.webp"]),
            logo: findStagedAssetUrl(["logo.png", "logo.webp", "logo.jpg", "logo.jpeg"]),
            discordBg: findStagedAssetUrl(["discord-bg.png", "discord-bg.jpg", "discord-bg.jpeg", "discord-bg.webp"]),
            iconDownload: findStagedAssetUrl(["icon-download.png", "icon-download.svg"]),
            iconFriends: findStagedAssetUrl(["icon-friends.png", "icon-friends.svg"]),
            iconSettings: findStagedAssetUrl(["icon-settings.png", "icon-settings.svg"]),
            music: findMusicUrl()
        }
    };

    pingFortWeb().then((res) => sendToLauncher({ type: "serverStatus", ...res }));
    checkForUpdates(false);
    return initPayload;
});

ipcMain.handle("launcher:ping", async () => {
    const res = await pingFortWeb();
    sendToLauncher({ type: "serverStatus", ...res });
    return res;
});

ipcMain.handle("launcher:launch", () => launchGame());

ipcMain.handle("launcher:saveSettings", (_ev, patch) => {
    const prevLang = settings.language;
    if (patch && SUPPORTED_LANGS.has(patch.language)) settings.language = patch.language;
    if (patch && typeof patch.hideAfterLaunch === "boolean") settings.hideAfterLaunch = patch.hideAfterLaunch;
    if (patch && typeof patch.musicVolume === "number") {
        settings.musicVolume = Math.max(0, Math.min(1, patch.musicVolume));
    }
    saveSettings();
    if (settings.language !== prevLang && gameWin && !gameWin.isDestroyed()) {
        gameWin.webContents.send("game:setLanguage", {
            lang: settings.language,
            bundle: getLangBundle(settings.language)
        });
    }
});

ipcMain.handle("launcher:saveRegion", (_ev, region) => {
    const reg = String(region || "eu");
    writeFileAtomic(path.join(dataDir(), "pending_prefs.json"), JSON.stringify({ region: reg }));
    const storagePath = path.join(dataDir(), "game_storage.json");
    const cur = readJsonFile(storagePath) || { who: "", prefs: { prefs: {} }, career: null };
    if (!cur.prefs || typeof cur.prefs !== "object") cur.prefs = { prefs: {} };
    if (!cur.prefs.prefs || typeof cur.prefs.prefs !== "object") cur.prefs.prefs = {};
    cur.prefs.prefs.region = reg;
    writeFileAtomic(storagePath, JSON.stringify(cur));
});

ipcMain.handle("launcher:syncStorage", () => {
    const storage = readJsonFile(path.join(dataDir(), "game_storage.json"));
    if (storage) sendToLauncher({ type: "gameStorage", data: storage });
});

ipcMain.handle("launcher:checkUpdate", () => checkForUpdates(true));
ipcMain.handle("launcher:installUpdate", () => installUpdate());
ipcMain.handle("launcher:openDiscord", () => shell.openExternal(DISCORD_URL));
ipcMain.handle("launcher:openDirectory", () => shell.openPath(path.dirname(app.getPath("exe"))));
ipcMain.handle("launcher:openAppData", () => shell.openPath(dataDir()));

ipcMain.on("win:minimize", () => launcherWin && launcherWin.minimize());
ipcMain.on("win:maximize", () => {
    if (!launcherWin) return;
    launcherWin.isMaximized() ? launcherWin.unmaximize() : launcherWin.maximize();
});
ipcMain.on("win:close", () => launcherWin && launcherWin.close());

// ---------- App lifecycle ----------
const gotLock = app.requestSingleInstanceLock();
if (!gotLock) {
    app.quit();
} else {
    app.on("second-instance", () => {
        if (launcherWin) {
            if (launcherWin.isMinimized()) launcherWin.restore();
            launcherWin.show();
            launcherWin.focus();
        }
    });

    app.whenReady().then(() => {
        loadSettings();
        // auto-allow game permissions (fullscreen, pointer lock, audio)
        const gameSession = session.fromPartition("persist:fortweb");
        gameSession.setPermissionRequestHandler((_wc, _perm, callback) => callback(true));

        createLauncherWindow();
        setInterval(() => {
            pingFortWeb().then((res) => sendToLauncher({ type: "serverStatus", ...res }));
        }, 30000);
    });

    app.on("window-all-closed", () => {
        if (process.platform !== "darwin") app.quit();
    });
}
