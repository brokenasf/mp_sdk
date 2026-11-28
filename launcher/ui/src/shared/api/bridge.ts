import { createStub } from "./stub.ts";
import type { Incoming, Outgoing } from "./protocol.ts";

// The transport to the launcher. In WebView2 messages go through window.chrome.webview; in a normal browser (npm run dev)
// a stub answers like the launcher, so every screen can be seen without Windows. Components do not use window.chrome.

interface WebView {
	postMessage(message: string): void;
	addEventListener(type: "message", listener: (event: { data: unknown }) => void): void;
}

const webview = (window as unknown as { chrome?: { webview?: WebView } }).chrome?.webview;
const listeners = new Set<(message: Incoming) => void>();

function deliver(message: Incoming) {
	listeners.forEach((listener) => listener(message));
}

// Subscribes to the messages of the launcher (or the stub); returns the function that unsubscribes.
export function subscribe(listener: (message: Incoming) => void): () => void {
	listeners.add(listener);
	return () => { listeners.delete(listener); };
}

const stub = webview ? null : createStub(deliver);

export function send(message: Outgoing) {
	if (webview) webview.postMessage(JSON.stringify(message));
	else stub?.(message);
}

if (webview) webview.addEventListener("message", (event) => deliver(event.data as Incoming));
