const fs = require("fs");
const path = require("path");

const desktopDir = path.resolve(__dirname, "..");
const repoRoot = path.resolve(desktopDir, "..");
const versionHeader = path.join(repoRoot, "src", "version.h");
const assetsSrc = path.join(repoRoot, "assets");
const stagedDir = path.join(desktopDir, "staged_assets");
const pkgPath = path.join(desktopDir, "package.json");

let version = "1.0.9";
let githubRepo = "businesskinexdev/FortWebLauncher";
let customUrl = "";

if (fs.existsSync(versionHeader)) {
    const h = fs.readFileSync(versionHeader, "utf8");
    const mv = h.match(/#define\s+APP_VERSION\s+"([^"]+)"/);
    if (mv) version = mv[1];
    const mg = h.match(/#define\s+UPDATE_GITHUB_REPO\s+L"([^"]*)"/);
    if (mg) githubRepo = mg[1];
    const mc = h.match(/#define\s+UPDATE_CUSTOM_JSON_URL\s+L"([^"]*)"/);
    if (mc) customUrl = mc[1];
}

// keep package.json version in sync with src/version.h
const pkg = JSON.parse(fs.readFileSync(pkgPath, "utf8"));
if (pkg.version !== version) {
    pkg.version = version;
    fs.writeFileSync(pkgPath, JSON.stringify(pkg, null, 2) + "\n", "utf8");
}

// stage shared assets into desktop/staged_assets/
fs.rmSync(stagedDir, { recursive: true, force: true });
fs.mkdirSync(stagedDir, { recursive: true });

if (fs.existsSync(assetsSrc)) {
    for (const entry of fs.readdirSync(assetsSrc, { withFileTypes: true })) {
        if (!entry.isFile()) continue;
        const ext = path.extname(entry.name).toLowerCase();
        if (ext === ".txt" || ext === ".md") continue;
        const srcFile = path.join(assetsSrc, entry.name);
        if (entry.name.toLowerCase() === "icon.png") {
            fs.copyFileSync(srcFile, path.join(desktopDir, "build", "icon.png"));
            continue;
        }
        if (ext === ".ico") continue;
        fs.copyFileSync(srcFile, path.join(stagedDir, entry.name.toLowerCase()));
    }
}

fs.writeFileSync(
    path.join(stagedDir, "config.json"),
    JSON.stringify({ version, githubRepo, customUrl }, null, 2) + "\n",
    "utf8"
);

console.log(`[prepare] Synced v${version} (${githubRepo}) and staged assets.`);
