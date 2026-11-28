import { createHash } from "node:crypto";
import { mkdirSync, readFileSync, readdirSync, writeFileSync } from "node:fs";
import { extname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const dist = fileURLToPath(new URL("./dist/", import.meta.url));
const output = resolve(process.argv[2]);
const types = {
	".html": "text/html; charset=utf-8",
	".css": "text/css; charset=utf-8",
	".js": "text/javascript; charset=utf-8",
	".json": "application/json",
	".woff": "font/woff",
	".woff2": "font/woff2",
	".png": "image/png",
	".jpg": "image/jpeg",
	".jpeg": "image/jpeg",
	".webp": "image/webp",
	".svg": "image/svg+xml",
	".ico": "image/x-icon",
};

const files = readdirSync(dist, { recursive: true, withFileTypes: true })
	.filter((entry) => entry.isFile())
	.map((entry) => join(entry.parentPath ?? entry.path, entry.name).slice(dist.length).replaceAll("\\", "/"))
	.sort();
if (!files.includes("index.html")) throw new Error("Vite output is missing index.html");
if (files.length > 64536) throw new Error("Too many Windows resources");

const resourceLines = ["#pragma code_page(65001)"];
const routeLines = [];
for (const [index, file] of files.entries()) {
	const type = types[extname(file)];
	if (!type) throw new Error(`Unknown content type for ${file}`);

	const id = 1000 + index;
	const fullPath = join(dist, file);
	const hash = createHash("sha256").update(readFileSync(fullPath)).digest("hex");
	const route = file.split("/").map(encodeURIComponent).join("/");
	resourceLines.push(`${id} RCDATA ${JSON.stringify(fullPath)} // ${hash}`);
	routeLines.push(`{ L"/${route}", ${id}, L"${type}" },`);
}

mkdirSync(output, { recursive: true });
writeFileSync(join(output, "launcher_ui.rc"), resourceLines.join("\n") + "\n");
writeFileSync(join(output, "launcher_ui.inc"), routeLines.join("\n") + "\n");
