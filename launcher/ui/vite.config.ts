import { defineConfig } from "vite";
import react from "@vitejs/plugin-react";

// The build is served from launcher.exe at https://launcher.local/, relative paths keep it
// openable from any folder.
export default defineConfig({
	base: "./",
	plugins: [react()],
	server: { port: 5174, strictPort: true },
});
