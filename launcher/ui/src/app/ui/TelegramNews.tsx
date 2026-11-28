import { useState } from "react";
import { useSettingsStore } from "../../entities/settings/model/useSettingsStore.ts";
import { launcher } from "../../shared/api/requests.ts";
import { useLang } from "../../shared/i18n/lang.tsx";
import { PageHeader } from "../../shared/ui/PageHeader.tsx";
import { SearchField } from "../../shared/ui/SearchField.tsx";
import type { TelegramPost } from "../../shared/lib/telegram.ts";

function NewsCards({ posts }: { posts: TelegramPost[] }) {
	const { lang, t } = useLang();
	return posts.map((post) => (
		<article key={post.id} className="min-w-0">
			<button type="button" onClick={() => launcher.openNews(post.id)}
				className="flex min-h-[150px] w-full flex-col rounded-lg border border-line bg-row p-4 text-left transition-colors hover:border-pink/60 hover:bg-raise">
				<time dateTime={post.date} className="text-[11px] font-semibold text-haze">{new Date(post.date).toLocaleDateString(lang)}</time>
				<span className="mt-3 line-clamp-4 whitespace-pre-line break-words text-[13px] leading-relaxed">{post.text || t.mediaPost}</span>
				<span className="mt-auto pt-2 text-xs font-bold text-pink">{t.openPost}</span>
			</button>
		</article>
	));
}

export function TelegramNews({ preview = false }: { preview?: boolean }) {
	const { t } = useLang();
	const posts = useSettingsStore((store) => store.posts);
	const [query, setQuery] = useState("");
	const shown = preview ? posts?.slice(0, 2) : posts?.filter((post) => post.text.toLocaleLowerCase().includes(query.trim().toLocaleLowerCase()));
	const channelLink = (
		<button type="button" className="text-xs font-bold text-pink hover:underline" onClick={() => launcher.openNews()}>@orvexmp</button>
	);
	return (
		<section aria-label={t.news}>
			{preview ? (
				<header className="mb-3 flex items-center justify-between">
					<h2 className="text-[14px] font-extrabold uppercase">{t.updates}</h2>
					{channelLink}
				</header>
			) : (
				<>
					<PageHeader icon="news" title={t.news} subtitle={t.newsSubtitle} action={channelLink} />
					{Boolean(posts?.length) && <div className="mb-4"><SearchField value={query} placeholder={t.newsSearch} onChange={setQuery} /></div>}
				</>
			)}
			{!posts?.length ? <p className="text-[13px] text-haze">{posts === null ? t.loading : t.newsUnavailable}</p> : shown?.length ? (
				<div className={preview ? "grid grid-cols-2 gap-3" : "grid grid-cols-3 gap-3"}><NewsCards posts={shown} /></div>
			) : <p className="text-[13px] text-haze">{t.newsEmpty}</p>}
		</section>
	);
}
