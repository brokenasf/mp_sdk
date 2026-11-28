import { StrictMode } from "react";
import { createRoot } from "react-dom/client";
import { App } from "./App.tsx";
import { startBridge } from "./model/startBridge.ts";
import "./index.css";

// Subscribe before rendering. App sends «ready» once its startup screen is mounted.
startBridge();

createRoot(document.getElementById("root")!).render(
	<StrictMode>
		<App />
	</StrictMode>,
);
