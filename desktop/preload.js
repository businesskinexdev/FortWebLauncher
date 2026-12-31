const { contextBridge, ipcRenderer } = require("electron");

contextBridge.exposeInMainWorld("launcherApi", {
    ready: () => ipcRenderer.invoke("launcher:ready"),
    ping: () => ipcRenderer.invoke("launcher:ping"),
    launch: () => ipcRenderer.invoke("launcher:launch"),
    saveSettings: (s) => ipcRenderer.invoke("launcher:saveSettings", s),
    saveRegion: (region) => ipcRenderer.invoke("launcher:saveRegion", region),
    syncStorage: () => ipcRenderer.invoke("launcher:syncStorage"),
    checkUpdate: () => ipcRenderer.invoke("launcher:checkUpdate"),
    installUpdate: () => ipcRenderer.invoke("launcher:installUpdate"),
    openDiscord: () => ipcRenderer.invoke("launcher:openDiscord"),
    openDirectory: () => ipcRenderer.invoke("launcher:openDirectory"),
    openAppData: () => ipcRenderer.invoke("launcher:openAppData"),
    winMinimize: () => ipcRenderer.send("win:minimize"),
    winMaximize: () => ipcRenderer.send("win:maximize"),
    winClose: () => ipcRenderer.send("win:close"),
    onEvent: (cb) => {
        const listener = (_ev, payload) => cb(payload);
        ipcRenderer.on("launcher:event", listener);
        return () => ipcRenderer.removeListener("launcher:event", listener);
    }
});
