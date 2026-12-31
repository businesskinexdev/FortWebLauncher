const { ipcRenderer } = require("electron");

const SKIP_TAGS = new Set(["SCRIPT", "STYLE", "NOSCRIPT", "TEXTAREA", "INPUT", "CODE", "PRE"]);
const NUMERIC_ONLY = /^[0-9.,:%+\-\/\s()#]+$/;
const CACHE_LIMIT = 3000;

function safeParse(str) {
    if (!str) return null;
    try { return JSON.parse(str); } catch { return null; }
}

function isCompletePrefs(obj) {
    return !!(
        obj && typeof obj === "object" && obj.prefs && typeof obj.prefs === "object" &&
        ("quality" in obj.prefs || "picture" in obj.prefs || "volume" in obj.prefs)
    );
}

// ---------- 1. LocalStorage bridge & persistent prefs backup ----------
const bootData = ipcRenderer.sendSync("game:getBootData") || {};

try {
    if (navigator.storage && typeof navigator.storage.persist === "function") {
        navigator.storage.persist().catch(() => {});
    }
} catch {}

if (window.location.origin === "https://fortwebgame.net") {
    try {
        if (bootData.prefsBackup) {
            const cur = safeParse(localStorage.getItem("fortweb-prefs"));
            const bak = safeParse(bootData.prefsBackup);
            if (!isCompletePrefs(cur) && isCompletePrefs(bak)) {
                localStorage.setItem("fortweb-prefs", JSON.stringify(bak));
            }
        }
        if (bootData.pendingPatch) {
            const patch = safeParse(bootData.pendingPatch);
            const root = safeParse(localStorage.getItem("fortweb-prefs"));
            if (patch && isCompletePrefs(root)) {
                for (const key of Object.keys(patch)) {
                    const val = patch[key];
                    if (key === "picture" && val && typeof val === "object") {
                        if (!root.prefs.picture || typeof root.prefs.picture !== "object") root.prefs.picture = {};
                        Object.assign(root.prefs.picture, val);
                    } else {
                        root.prefs[key] = val;
                    }
                }
                localStorage.setItem("fortweb-prefs", JSON.stringify(root));
                ipcRenderer.send("game:prefsApplied");
            }
        }
    } catch {}

    let lastSent = "";
    let lastBackup = "";
    function pushSnapshot(force) {
        try {
            const prefsRaw = localStorage.getItem("fortweb-prefs");
            const prefsObj = safeParse(prefsRaw);
            if (isCompletePrefs(prefsObj) && prefsRaw && prefsRaw !== lastBackup) {
                lastBackup = prefsRaw;
                ipcRenderer.send("game:prefsBackup", prefsRaw);
            }
            const snap = {
                who: localStorage.getItem("fortweb.career.who") || "",
                prefs: prefsObj,
                career: safeParse(localStorage.getItem("fortweb.career"))
            };
            const serialized = JSON.stringify(snap);
            if (force || serialized !== lastSent) {
                lastSent = serialized;
                ipcRenderer.send("game:storageUpdate", serialized);
            }
        } catch {}
    }

    let pushTimer = null;
    function schedulePush() {
        if (pushTimer) clearTimeout(pushTimer);
        pushTimer = setTimeout(() => pushSnapshot(false), 300);
    }

    const origSet = Storage.prototype.setItem;
    Storage.prototype.setItem = function (k, v) {
        origSet.apply(this, arguments);
        if (this === window.localStorage && typeof k === "string" && k.indexOf("fortweb") === 0) {
            schedulePush();
        }
    };

    const origRemove = Storage.prototype.removeItem;
    Storage.prototype.removeItem = function (k) {
        origRemove.apply(this, arguments);
        if (this === window.localStorage && typeof k === "string" && k.indexOf("fortweb") === 0) {
            schedulePush();
        }
    };

    pushSnapshot(true);
    window.addEventListener("load", () => setTimeout(() => pushSnapshot(true), 1200));
    window.addEventListener("pagehide", () => pushSnapshot(true));
    setInterval(() => pushSnapshot(false), 4000);
}

// ---------- 2. Real-time O(1) DOM + 2D-canvas translator ----------
const ctx = {
    lang: "en",
    exactMap: new Map(),
    lowerMap: new Map(),
    patterns: [],
    resultCache: new Map(),
    originalText: new WeakMap(),
    lastWritten: new WeakMap(),
    originalAttrs: new WeakMap(),
    observedRoots: new WeakSet(),
    observer: null,
    started: false
};

function matchCase(source, target) {
    const low = source.toLowerCase();
    return (source === source.toUpperCase() && source !== low) ? target.toUpperCase() : target;
}

function translateCore(trimmed) {
    if (ctx.lang === "en") return null;
    if (trimmed.length < 2 || NUMERIC_ONLY.test(trimmed)) return null;

    const cached = ctx.resultCache.get(trimmed);
    if (cached !== undefined) return cached;

    let out = ctx.exactMap.get(trimmed);
    if (out === undefined) {
        const found = ctx.lowerMap.get(trimmed.toLowerCase());
        if (found !== undefined) out = matchCase(trimmed, found);
    }
    if (out === undefined && ctx.patterns.length > 0 && trimmed.length <= 180) {
        for (let i = 0; i < ctx.patterns.length; ++i) {
            const p = ctx.patterns[i];
            if (p.re.test(trimmed)) {
                out = matchCase(trimmed, trimmed.replace(p.re, p.rep));
                break;
            }
        }
    }

    const finalVal = (out !== undefined && out !== trimmed) ? out : null;
    if (ctx.resultCache.size >= CACHE_LIMIT) ctx.resultCache.clear();
    ctx.resultCache.set(trimmed, finalVal);
    return finalVal;
}

function translateWithPadding(raw) {
    if (!raw || raw.length < 2) return null;
    const trimmed = raw.trim();
    if (trimmed.length < 2) return null;
    const hit = translateCore(trimmed);
    if (hit === null) return null;
    const lead = raw.indexOf(trimmed);
    return raw.slice(0, lead) + hit + raw.slice(lead + trimmed.length);
}

function isSkippableParent(node) {
    const parent = node.parentNode;
    if (!parent) return true;
    if (parent.nodeType === 1) {
        const tag = (parent.tagName || "").toUpperCase();
        if (SKIP_TAGS.has(tag) || parent.isContentEditable) return true;
    }
    return false;
}

function translateTextNode(node) {
    const cur = node.nodeValue;
    if (!cur || isSkippableParent(node)) return;

    const last = ctx.lastWritten.get(node);
    if (last !== cur) ctx.originalText.set(node, cur);
    const source = ctx.originalText.get(node) || cur;

    if (ctx.lang === "en") {
        if (cur !== source) {
            ctx.lastWritten.set(node, source);
            node.nodeValue = source;
        }
        return;
    }

    if (source.length < 2) return;
    const next = translateWithPadding(source);
    const desired = (next !== null) ? next : source;
    if (desired !== cur) {
        ctx.lastWritten.set(node, desired);
        node.nodeValue = desired;
    }
}

function translateAttr(el, attrName) {
    if (!el.hasAttribute(attrName)) return;
    const cur = el.getAttribute(attrName);
    if (!cur) return;

    let map = ctx.originalAttrs.get(el);
    if (!map) { map = {}; ctx.originalAttrs.set(el, map); }
    if (!(attrName in map)) map[attrName] = cur;
    const source = map[attrName];

    if (ctx.lang === "en") {
        if (cur !== source) el.setAttribute(attrName, source);
        return;
    }
    const next = translateWithPadding(source);
    const desired = (next !== null) ? next : source;
    if (desired !== cur) el.setAttribute(attrName, desired);
}

function translateAttrs(el) {
    if (!el || el.nodeType !== 1) return;
    if (SKIP_TAGS.has((el.tagName || "").toUpperCase())) return;
    translateAttr(el, "placeholder");
    translateAttr(el, "title");
}

function observeRoot(rootNode) {
    if (!rootNode || ctx.observedRoots.has(rootNode)) return;
    ctx.observedRoots.add(rootNode);
    ctx.observer.observe(rootNode, { childList: true, subtree: true, characterData: true });
}

function walkSubtree(rootNode) {
    if (!rootNode) return;
    if (rootNode.nodeType === 3) { translateTextNode(rootNode); return; }
    if (rootNode.nodeType !== 1 && rootNode.nodeType !== 11) return;
    if (rootNode.nodeType === 1) {
        if (SKIP_TAGS.has((rootNode.tagName || "").toUpperCase())) return;
        translateAttrs(rootNode);
        if (rootNode.shadowRoot) {
            observeRoot(rootNode.shadowRoot);
            walkSubtree(rootNode.shadowRoot);
        }
    }
    const walker = document.createTreeWalker(rootNode, NodeFilter.SHOW_TEXT, null);
    let n;
    while ((n = walker.nextNode())) translateTextNode(n);
    if (rootNode.querySelectorAll) {
        const els = rootNode.querySelectorAll("input[placeholder], textarea[placeholder], [title]");
        for (let i = 0; i < els.length; ++i) translateAttrs(els[i]);
    }
}

try {
    const origAttach = Element.prototype.attachShadow;
    if (origAttach) {
        Element.prototype.attachShadow = function () {
            const sr = origAttach.apply(this, arguments);
            if (sr) { observeRoot(sr); walkSubtree(sr); }
            return sr;
        };
    }
} catch {}

try {
    const proto = CanvasRenderingContext2D && CanvasRenderingContext2D.prototype;
    if (proto) {
        for (const method of ["fillText", "strokeText"]) {
            if (!proto[method]) continue;
            const orig = proto[method];
            proto[method] = function (text, x, y, maxWidth) {
                if (ctx.lang !== "en" && typeof text === "string" && text.length >= 2) {
                    const hit = translateWithPadding(text);
                    if (hit !== null) text = hit;
                }
                return maxWidth === undefined ? orig.call(this, text, x, y) : orig.call(this, text, x, y, maxWidth);
            };
        }
        if (proto.measureText) {
            const origMeasure = proto.measureText;
            proto.measureText = function (text) {
                if (ctx.lang !== "en" && typeof text === "string" && text.length >= 2) {
                    const hit = translateWithPadding(text);
                    if (hit !== null) text = hit;
                }
                return origMeasure.call(this, text);
            };
        }
    }
} catch {}

ctx.observer = new MutationObserver((mutations) => {
    if (ctx.lang === "en") return;
    const touched = new Set();
    for (let i = 0; i < mutations.length; ++i) {
        const m = mutations[i];
        if (m.type === "characterData") touched.add(m.target);
        else if (m.type === "childList") {
            for (let j = 0; j < m.addedNodes.length; ++j) touched.add(m.addedNodes[j]);
        }
    }
    touched.forEach(walkSubtree);
});

function startObserving() {
    const rootEl = document.documentElement || document.body;
    if (!rootEl) { setTimeout(startObserving, 16); return; }
    ctx.started = true;
    observeRoot(rootEl);
    walkSubtree(rootEl);
    let sweeps = 0;
    const t = setInterval(() => {
        sweeps++;
        if (document.documentElement && ctx.lang !== "en") walkSubtree(document.documentElement);
        if (sweeps >= 16) clearInterval(t);
    }, 500);
}

function applyTranslationBundle(lang, bundle) {
    ctx.lang = lang || "en";
    ctx.exactMap.clear();
    ctx.lowerMap.clear();
    ctx.patterns = [];
    ctx.resultCache.clear();

    if (ctx.lang !== "en" && bundle && typeof bundle === "object") {
        const exactObj = bundle.exact || {};
        for (const k of Object.keys(exactObj)) {
            const v = exactObj[k];
            if (typeof v !== "string") continue;
            ctx.exactMap.set(k, v);
            const lk = k.toLowerCase();
            if (!ctx.lowerMap.has(lk)) ctx.lowerMap.set(lk, v);
        }
        const patArr = Array.isArray(bundle.patterns) ? bundle.patterns : [];
        for (let i = 0; i < patArr.length; ++i) {
            const p = patArr[i];
            if (!p || typeof p.match !== "string" || typeof p.replace !== "string") continue;
            try { ctx.patterns.push({ re: new RegExp(p.match, "i"), rep: p.replace }); } catch {}
        }
    }

    if (ctx.started) {
        if (document.documentElement) walkSubtree(document.documentElement);
    } else if (document.readyState === "loading") {
        document.addEventListener("DOMContentLoaded", startObserving, { once: true });
    } else {
        startObserving();
    }
}

if (bootData.lang && bootData.lang !== "en" && bootData.translationBundle) {
    applyTranslationBundle(bootData.lang, bootData.translationBundle);
}

ipcRenderer.on("game:setLanguage", (_ev, payload) => {
    applyTranslationBundle(payload.lang, payload.bundle);
});
