export interface TelegramPost {
	id: number;
	text: string;
	date: string;
}

export function parseTelegramPosts(html: string): TelegramPost[] {
	// Template contents stay inert. React renders only text and dates extracted from them.
	const template = document.createElement("template");
	template.innerHTML = html;
	const posts = new Map<number, TelegramPost>();
	for (const element of template.content.querySelectorAll<HTMLElement>(".tgme_widget_message[data-post]")) {
		const match = /^orvexmp\/(\d+)$/i.exec(element.dataset.post ?? "");
		const date = element.querySelector(".tgme_widget_message_date time[datetime]")?.getAttribute("datetime") ?? "";
		if (!match || Number.isNaN(Date.parse(date))) continue;
		const id = Number(match[1]);
		if (!Number.isSafeInteger(id) || id < 1) continue;
		const body = element.querySelector(".tgme_widget_message_text");
		body?.querySelectorAll("br").forEach((line) => line.replaceWith("\n"));
		posts.set(id, { id, date, text: body?.textContent?.trim() ?? "" });
	}
	return [...posts.values()].sort((a, b) => b.id - a.id);
}
