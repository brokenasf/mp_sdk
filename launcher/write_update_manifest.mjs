import { createHash } from "node:crypto";
import { readFileSync, renameSync, writeFileSync } from "node:fs";
import { dirname, join } from "node:path";

const executable = process.argv[2];
const bytes = readFileSync(executable);
const manifest = {
	version: 1,
	size: bytes.length,
	sha256: createHash("sha256").update(bytes).digest("hex"),
};

const output = join(dirname(executable), "manifest.json");
const temporary = output + ".tmp";
writeFileSync(temporary, JSON.stringify(manifest, null, 2) + "\n");
renameSync(temporary, output);
