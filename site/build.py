# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster
"""Build the public web site (GitHub Pages) of TabScoreSync.

The output contains only what is meant to be published:
  - the landing, privacy and thank-you pages (site/pages/, English and Japanese),
  - the user manual, rendered from docs/manual/<lang>/*.md,
  - the files in site/assets/,
  - sitemap.xml, listing every page that may be indexed, with the hreflang pairs of the two languages.

Usage:
  python site/build.py [--out build/site] [--draft]

--draft shows placeholders for missing images and links, for a local preview. Without it, a missing optional image
is left out and an empty link falls back to the text given in the page; each one is reported as a warning (as a
GitHub Actions annotation when running in Actions). Broken internal links and anchors are errors.
"""

from __future__ import annotations

import argparse
import html
import json
import os
import posixpath
import re
import shutil
import sys
import struct
import unicodedata
import xml.etree.ElementTree as ET
from dataclasses import dataclass
from html.parser import HTMLParser
from pathlib import Path, PurePosixPath
from urllib.parse import quote, unquote

from markdown_it import MarkdownIt

SITE_DIR = Path(__file__).resolve().parent
REPO_DIR = SITE_DIR.parent
MANUAL_DIR = REPO_DIR / "docs" / "manual"
ICON_DIR = REPO_DIR / "resources" / "icon" / "svg"
VST_DIR = REPO_DIR / "resources" / "vst"
ICON_PNG_DIR = REPO_DIR / "resources" / "icon" / "png"
LANGS = ("en", "ja")

IN_ACTIONS = os.environ.get("GITHUB_ACTIONS") == "true"


class BuildError(Exception):
    pass


warnings: list[str] = []


def warn(message: str) -> None:
    warnings.append(message)
    print(f"::warning::{message}" if IN_ACTIONS else f"warning: {message}", file=sys.stderr)


# --------------------------------------------------------------------------------------------------------------------
# Templating


def parse_front_matter(text: str, source: Path) -> tuple[dict[str, str], str]:
    """Split "---\\nkey: value\\n---\\n" from the body. Values are plain strings."""
    if not text.startswith("---\n"):
        raise BuildError(f"{source}: missing front matter")
    end = text.find("\n---\n", 4)
    if end < 0:
        raise BuildError(f"{source}: unterminated front matter")
    meta: dict[str, str] = {}
    for line in text[4:end].splitlines():
        if not line.strip():
            continue
        key, sep, value = line.partition(":")
        if not sep:
            raise BuildError(f"{source}: bad front matter line {line!r}")
        meta[key.strip()] = value.strip()
    return meta, text[end + 5 :]


PLACEHOLDER = re.compile(r"\{\{\s*([a-z0-9_.]+)\s*\}\}")
CONDITIONAL = re.compile(r"<!--if:([a-z0-9_]+)-->(.*?)(?:<!--else-->(.*?))?<!--endif-->", re.S)
OPTIONAL_IMAGE = re.compile(r"<!--image:([^|>]+)\|([^|>]*)(?:\|([^>]*))?-->")


def substitute(text: str, values: dict[str, str], source: str) -> str:
    def repl(match: re.Match[str]) -> str:
        key = match.group(1)
        if key not in values:
            raise BuildError(f"{source}: unknown placeholder {{{{{key}}}}}")
        return values[key]

    return PLACEHOLDER.sub(repl, text)


def apply_conditionals(text: str, config: dict[str, str], source: str, draft: bool) -> str:
    """<!--if:key-->A<!--else-->B<!--endif--> keeps A when config[key] is set, else B (and warns)."""

    def repl(match: re.Match[str]) -> str:
        key, when_set, when_empty = match.group(1), match.group(2), match.group(3) or ""
        if key not in config:
            raise BuildError(f"{source}: unknown condition {key!r}")
        if config[key]:
            return when_set
        warn(f"{source}: '{key}' is not set in site.json; the page shows its fallback text")
        if draft:
            return f'<span class="draft-marker">[{html.escape(key)} not set]</span>' + when_empty
        return when_empty

    return CONDITIONAL.sub(repl, text)


def apply_optional_images(text: str, page_dir: PurePosixPath, out_dir: Path, source: str, draft: bool) -> str:
    """<!--image:assets/images/x.png|alt|caption--> becomes a <figure> when the file exists in site/."""

    def repl(match: re.Match[str]) -> str:
        site_path, alt, caption = match.group(1).strip(), match.group(2).strip(), (match.group(3) or "").strip()
        src = relative_url(page_dir, PurePosixPath(site_path))
        if (SITE_DIR / site_path).is_file():
            figcaption = f"<figcaption>{caption}</figcaption>" if caption else ""
            return f'<figure class="shot"><img src="{src}" alt="{html.escape(alt)}" loading="lazy">{figcaption}</figure>'
        warn(f"{source}: image {site_path} is missing; it is left out")
        if draft:
            return (
                f'<figure class="shot placeholder"><div>Image to come: {html.escape(site_path)}<br>'
                f"<small>{html.escape(alt)}</small></div></figure>"
            )
        return ""

    return OPTIONAL_IMAGE.sub(repl, text)


def relative_url(from_dir: PurePosixPath, target: PurePosixPath) -> str:
    rel = posixpath.relpath(str(target), str(from_dir) if str(from_dir) else ".")
    return rel


def root_prefix(page_path: PurePosixPath) -> str:
    depth = len(page_path.parent.parts)
    return "../" * depth if depth else "./"


# --------------------------------------------------------------------------------------------------------------------
# Markdown (the manual)


def github_slug(text: str) -> str:
    """Heading id the way GitHub makes it: lower case, keep letters, digits, '-', '_' and spaces, spaces to '-'."""
    text = text.strip().lower()
    out = []
    for ch in text:
        if ch == " ":
            out.append("-")
        elif ch in "-_":
            out.append(ch)
        elif unicodedata.category(ch)[0] in ("L", "N") or unicodedata.category(ch) == "Mn":
            out.append(ch)
    return "".join(out)


# Japanese and full-width ranges: CJK punctuation, kana, ideographs, compatibility ideographs, full-width forms.
CJK = "\u3000-\u30ff\u3400-\u4dbf\u4e00-\u9fff\uf900-\ufaff\uff00-\uffef"
CJK_LINE_BREAK = re.compile(f"(?<=[{CJK}])\n[ \t]*(?=[{CJK}])")


def join_cjk_lines(text: str) -> str:
    """Drop a line break between two Japanese characters: browsers would show it as a space."""
    return CJK_LINE_BREAK.sub("", text)


HTML_COMMENT = re.compile(r"<!--.*?-->\n?", re.S)


def make_markdown() -> MarkdownIt:
    md = MarkdownIt("commonmark", {"html": True, "linkify": False, "typographer": False})
    md.enable(["table", "strikethrough"])

    def heading_ids(state) -> None:  # type: ignore[no-untyped-def]
        seen: dict[str, int] = {}
        tokens = state.tokens
        for i, token in enumerate(tokens):
            if token.type != "heading_open":
                continue
            inline = tokens[i + 1]
            plain = "".join(
                child.content for child in (inline.children or []) if child.type in ("text", "code_inline")
            )
            slug = github_slug(plain)
            count = seen.get(slug, 0)
            seen[slug] = count + 1
            token.attrSet("id", slug if count == 0 else f"{slug}-{count}")

    md.core.ruler.push("heading_ids", heading_ids)
    return md


MD_LINK = re.compile(r'(href=")(?!https?:|mailto:|#)([^"#]+?)\.md((?:#[^"]*)?")')


def render_manual_page(md: MarkdownIt, source: Path) -> tuple[str, str]:
    text = source.read_text(encoding="utf-8")
    text = HTML_COMMENT.sub("", text)
    body = md.render(text)
    body = MD_LINK.sub(r"\1\2.html\3", body)
    title_match = re.search(r"<h1[^>]*>(.*?)</h1>", body, re.S)
    if not title_match:
        raise BuildError(f"{source}: no '# ' title")
    title = re.sub(r"<[^>]+>", "", title_match.group(1)).strip()
    return html.unescape(title), body


# --------------------------------------------------------------------------------------------------------------------
# Link check


class LinkCollector(HTMLParser):
    def __init__(self) -> None:
        super().__init__(convert_charrefs=True)
        self.ids: set[str] = set()
        self.links: list[str] = []

    def handle_starttag(self, tag: str, attrs: list[tuple[str, str | None]]) -> None:
        for name, value in attrs:
            if value is None:
                continue
            if name in ("id", "name"):
                self.ids.add(value)
            elif (name == "href" and tag in ("a", "link")) or (name == "src" and tag in ("img", "script")):
                self.links.append(value)


def check_links(out_dir: Path, skip: set[str]) -> None:
    pages: dict[str, LinkCollector] = {}
    for path in out_dir.rglob("*.html"):
        rel = path.relative_to(out_dir).as_posix()
        collector = LinkCollector()
        collector.feed(path.read_text(encoding="utf-8"))
        pages[rel] = collector
    errors = []
    for rel, collector in pages.items():
        if rel in skip:
            continue
        base = PurePosixPath(rel).parent
        for link in collector.links:
            if re.match(r"^[a-z][a-z0-9+.-]*:", link, re.I) or link.startswith("//"):
                continue  # external (https:, mailto:)
            target, _, fragment = link.partition("#")
            # Markdown output percent-encodes non-ASCII; browsers compare the decoded text with the id.
            target, fragment = unquote(target), unquote(fragment)
            if target:
                resolved = posixpath.normpath(posixpath.join(str(base), target))
                if resolved.startswith(".."):
                    errors.append(f"{rel}: link leaves the site: {link}")
                    continue
                file_path = out_dir / resolved
                if file_path.is_dir():
                    resolved = posixpath.join(resolved, "index.html")
                    file_path = out_dir / resolved
                if not file_path.is_file():
                    errors.append(f"{rel}: broken link {link}")
                    continue
            else:
                resolved = rel
            if fragment:
                page = pages.get(resolved)
                if page is None or fragment not in page.ids:
                    errors.append(f"{rel}: missing anchor {link}")
    if errors:
        raise BuildError("broken internal links:\n  " + "\n  ".join(sorted(errors)))


def check_vst_logo(out_dir: Path, skip: set[str]) -> None:
    """Every page shows the VST Compatible logo in the page itself (see VST_LOGO)."""
    missing = []
    for path in out_dir.rglob("*.html"):
        rel = path.relative_to(out_dir).as_posix()
        text = path.read_text(encoding="utf-8")
        main = text[text.find("<main") : text.find("</main>")]
        if rel not in skip and VST_LOGO_SITE_PATH not in main:
            missing.append(rel)
    if missing:
        raise BuildError("pages without the VST Compatible logo:\n  " + "\n  ".join(sorted(missing)))


def check_manual_nav(nav: list[dict[str, object]], rendered: dict[str, dict[str, tuple[str, str]]]) -> None:
    """The navigation tree must list every manual page once, name only pages that exist, and match the contents."""
    errors = []
    listed = [stem for section in nav for stem in section["pages"]]  # type: ignore[union-attr]
    for stem in sorted({s for s in listed if listed.count(s) > 1}):
        errors.append(f"page {stem} is listed more than once in manual_nav")
    for section in nav:
        for lang_key in LANGS:
            if lang_key not in section["title"]:  # type: ignore[operator]
                errors.append(f"manual_nav section {section['id']} has no {lang_key} title")
    for lang in LANGS:
        pages = {stem for stem in rendered[lang] if stem != "index"}
        for stem in sorted(set(listed) - pages):
            errors.append(f"manual/{lang}/{stem}.md is in manual_nav but does not exist")
        for stem in sorted(pages - set(listed)):
            errors.append(f"manual/{lang}/{stem}.md is not in manual_nav")
        contents = rendered[lang]["index"][1] if "index" in rendered[lang] else ""
        for stem in listed:
            if f'href="{stem}.html"' not in contents:
                errors.append(f"manual/{lang}/index.md does not link to {stem}.md")
    if errors:
        raise BuildError("manual navigation:\n  " + "\n  ".join(errors))


def manual_nav_html(
    nav: list[dict[str, object]], rendered: dict[str, tuple[str, str]], stem: str, lang: str, strings: dict[str, str]
) -> str:
    """The pages of the section that holds `stem`, shown under the title of the page."""
    for section in nav:
        pages: list[str] = section["pages"]  # type: ignore[assignment]
        if stem not in pages:
            continue
        section_title = html.escape(section["title"][lang])  # type: ignore[index]
        items = []
        for page in pages:
            label = html.escape(rendered[page][0])
            if page == stem:
                items.append(f'<li class="current"><span aria-current="page">{label}</span></li>')
            else:
                items.append(f'<li><a href="{page}.html">{label}</a></li>')
        return (
            f'<nav class="manual-nav" aria-label="{section_title}">'
            f'<p class="manual-nav-title"><a href="index.html">{html.escape(strings["nav_manual"])}</a>'
            f" › <strong>{section_title}</strong></p><ul>{''.join(items)}</ul></nav>"
        )
    return ""


# --------------------------------------------------------------------------------------------------------------------
# Search engines: canonical URLs, Open Graph, structured data, sitemap


@dataclass
class PageRecord:
    """What the head of a page and the sitemap need to know about one built page."""

    rel: PurePosixPath  # path in the output folder, e.g. manual/en/install.html
    lang: str
    title: str  # plain text (not HTML-escaped)
    description: str  # plain text
    alt: PurePosixPath | None  # the same page in the other language, when there is one
    indexable: bool  # False for pages marked "robots: noindex" in their front matter


@dataclass
class OgImage:
    url: str
    width: int
    height: int
    alt: str
    card: str  # the twitter:card value


OG_LOCALES = {"en": "en_US", "ja": "ja_JP"}
HOME_PAGES = {PurePosixPath("index.html"), PurePosixPath("ja/index.html")}
LICENSE_URL = "https://www.gnu.org/licenses/agpl-3.0.html"
OG_FALLBACK = "assets/og-icon.png"  # the app icon, copied from resources/icon/png/ when there is no site/ og_image


def page_url(config: dict[str, str], rel: PurePosixPath) -> str:
    """Absolute URL of a page. A folder's index.html is shown as the folder (the form of the base URL itself)."""
    path = rel.as_posix()
    if path == "index.html":
        path = ""
    elif path.endswith("/index.html"):
        path = path[: -len("index.html")]
    return config["base_url"] + quote(path)


def png_size(path: Path) -> tuple[int, int]:
    data = path.read_bytes()[:24]
    if len(data) < 24 or data[:8] != b"\x89PNG\r\n\x1a\n":
        raise BuildError(f"{path}: not a PNG file")
    width, height = struct.unpack(">II", data[16:24])
    return width, height


def prepare_og_image(config: dict[str, str], out_dir: Path) -> OgImage:
    """The preview image of shared links. A 1200 x 630 PNG named by site.json's og_image gives a large card; until it
    exists, the square app icon is used with the small card (and the build warns)."""
    alt = "TabScoreSync"
    configured = config.get("og_image", "")
    if configured and not configured.startswith("assets/"):
        raise BuildError(f"og_image {configured!r} must be under assets/ (only site/assets/ is published)")
    if configured and (SITE_DIR / configured).is_file():
        width, height = png_size(SITE_DIR / configured)
        if (width, height) != (1200, 630):
            warn(f"{configured} is {width} x {height}; link previews work best at 1200 x 630")
        return OgImage(config["base_url"] + quote(configured), width, height, alt, "summary_large_image")
    warn(f"og_image {configured!r} is missing; link previews use the app icon (a 1200 x 630 PNG is needed)")
    icon = ICON_PNG_DIR / "TabScoreSync-512.png"
    shutil.copyfile(icon, out_dir / OG_FALLBACK)
    width, height = png_size(icon)
    return OgImage(config["base_url"] + OG_FALLBACK, width, height, "TabScoreSync app icon", "summary")


def json_ld(data: dict[str, object]) -> str:
    """A JSON-LD script. "<" is escaped so that no text can close the script element."""
    text = json.dumps(data, ensure_ascii=False, indent=2).replace("<", "\\u003c")
    return f'<script type="application/ld+json">\n{text}\n</script>'


def software_application(config: dict[str, str], rec: PageRecord, og: OgImage) -> dict[str, object]:
    # No offers or price: the site deliberately shows no price (the store pages do).
    return {
        "@context": "https://schema.org",
        "@type": "SoftwareApplication",
        "name": "TabScoreSync",
        "description": rec.description,
        "url": page_url(config, rec.rel),
        "inLanguage": rec.lang,
        "applicationCategory": "MultimediaApplication",
        "operatingSystem": "Windows 10, Windows 11",
        "downloadUrl": config["releases_url"],
        "license": LICENSE_URL,
        "image": og.url,
        "author": {"@type": "Person", "name": "Shin-plaster", "url": posixpath.dirname(config["repo_url"])},
    }


def seo_head(config: dict[str, str], rec: PageRecord, og: OgImage) -> str:
    """The head elements for search engines and link previews of one page."""
    if not rec.indexable:
        return '<meta name="robots" content="noindex">'
    esc = lambda text: html.escape(text, quote=True)  # noqa: E731
    url = page_url(config, rec.rel)
    lines = [f'<link rel="canonical" href="{esc(url)}">']
    if rec.alt is not None:
        by_lang = {rec.lang: url, ("ja" if rec.lang == "en" else "en"): page_url(config, rec.alt)}
        for lang in LANGS:
            lines.append(f'<link rel="alternate" hreflang="{lang}" href="{esc(by_lang[lang])}">')
        lines.append(f'<link rel="alternate" hreflang="x-default" href="{esc(by_lang["en"])}">')
    og_tags = [
        ("og:site_name", "TabScoreSync"),
        ("og:type", "website"),
        ("og:title", rec.title),
        ("og:description", rec.description),
        ("og:url", url),
        ("og:locale", OG_LOCALES[rec.lang]),
    ]
    if rec.alt is not None:
        og_tags.append(("og:locale:alternate", OG_LOCALES["ja" if rec.lang == "en" else "en"]))
    og_tags += [
        ("og:image", og.url),
        ("og:image:width", str(og.width)),
        ("og:image:height", str(og.height)),
        ("og:image:alt", og.alt),
    ]
    lines += [f'<meta property="{name}" content="{esc(value)}">' for name, value in og_tags]
    lines.append(f'<meta name="twitter:card" content="{og.card}">')
    if rec.rel in HOME_PAGES:
        # Tokens that prove the ownership of the site to the search engines' webmaster tools (empty = not emitted).
        for key, name in (("google_site_verification", "google-site-verification"), ("bing_site_verification", "msvalidate.01")):
            if config.get(key, "").strip():
                lines.append(f'<meta name="{name}" content="{esc(config[key].strip())}">')
        lines.append(json_ld(software_application(config, rec, og)))
    return "\n".join(lines)


def build_sitemap(config: dict[str, str], records: list[PageRecord]) -> str:
    """sitemap.xml: every indexable page, with the hreflang pair of the two languages where there is one."""
    esc = html.escape
    entries = []
    for rec in sorted((r for r in records if r.indexable), key=lambda r: page_url(config, r.rel)):
        url = page_url(config, rec.rel)
        lines = [f"  <url>\n    <loc>{esc(url)}</loc>"]
        if rec.alt is not None:
            by_lang = {rec.lang: url, ("ja" if rec.lang == "en" else "en"): page_url(config, rec.alt)}
            for lang in LANGS:
                lines.append(f'    <xhtml:link rel="alternate" hreflang="{lang}" href="{esc(by_lang[lang])}"/>')
            lines.append(f'    <xhtml:link rel="alternate" hreflang="x-default" href="{esc(by_lang["en"])}"/>')
        lines.append("  </url>")
        entries.append("\n".join(lines))
    return (
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        '<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9" xmlns:xhtml="http://www.w3.org/1999/xhtml">\n'
        + "\n".join(entries)
        + "\n</urlset>\n"
    )


class HeadCollector(HTMLParser):
    """The canonical URL and the robots directive of a page."""

    def __init__(self) -> None:
        super().__init__(convert_charrefs=True)
        self.canonical: list[str] = []
        self.robots: list[str] = []

    def handle_starttag(self, tag: str, attrs: list[tuple[str, str | None]]) -> None:
        a = dict(attrs)
        if tag == "link" and a.get("rel") == "canonical":
            self.canonical.append(a.get("href") or "")
        elif tag == "meta" and a.get("name") == "robots":
            self.robots.append(a.get("content") or "")


def check_seo(out_dir: Path, config: dict[str, str], records: list[PageRecord]) -> None:
    """The language pairs are reciprocal; each indexable page has its own canonical URL and is in the sitemap, and
    each noindex page is not; every URL of the sitemap is a page of the build."""
    errors = []
    by_rel = {rec.rel: rec for rec in records}
    for rec in records:
        if not rec.indexable:
            continue
        if rec.alt is not None:
            other = by_rel.get(rec.alt)
            if other is None or not other.indexable or other.alt != rec.rel or other.lang == rec.lang:
                errors.append(f"{rec.rel}: its alternate {rec.alt} is not the same page in the other language")
    base = config["base_url"]
    sitemap_urls = [
        loc.text or ""
        for loc in ET.fromstring((out_dir / "sitemap.xml").read_text(encoding="utf-8")).iter(
            "{http://www.sitemaps.org/schemas/sitemap/0.9}loc"
        )
    ]
    expected = {page_url(config, rec.rel) for rec in records if rec.indexable}
    for url in sorted(set(sitemap_urls) ^ expected):
        errors.append(f"sitemap.xml: {url} {'is not a page that may be indexed' if url in sitemap_urls else 'is missing'}")
    if len(sitemap_urls) != len(set(sitemap_urls)):
        errors.append("sitemap.xml: a URL is listed twice")
    for url in sitemap_urls:
        if not url.startswith(base):
            errors.append(f"sitemap.xml: {url} is outside {base}")
            continue
        path = unquote(url[len(base) :])
        if path == "" or path.endswith("/"):
            path += "index.html"
        if not (out_dir / path).is_file():
            errors.append(f"sitemap.xml: {url} is not a file of the build")
    for rec in records:
        head = HeadCollector()
        head.feed((out_dir / rec.rel).read_text(encoding="utf-8"))
        if rec.indexable:
            if head.canonical != [page_url(config, rec.rel)]:
                errors.append(f"{rec.rel}: canonical is {head.canonical}, expected {page_url(config, rec.rel)}")
            if any("noindex" in value for value in head.robots):
                errors.append(f"{rec.rel}: is indexable but has a noindex directive")
        else:
            if not any("noindex" in value for value in head.robots):
                errors.append(f"{rec.rel}: has no noindex directive")
    if errors:
        raise BuildError("search engine metadata:\n  " + "\n  ".join(errors))


# --------------------------------------------------------------------------------------------------------------------
# Build


def load_config() -> tuple[dict[str, str], dict[str, dict[str, str]], list[dict[str, object]]]:
    data = json.loads((SITE_DIR / "site.json").read_text(encoding="utf-8"))
    strings = data.pop("strings")
    manual_nav = data.pop("manual_nav")
    config = {key: str(value) for key, value in data.items() if not key.startswith("_")}
    # The Download buttons link the installer of one release directly. The file name is the one that
    # packaging/windows/build-installer.ps1 gives it; it has the version in it, so releases/latest/download/ would
    # break with the next release.
    version = config.get("release_version", "")
    if not re.fullmatch(r"\d+\.\d+\.\d+", version):
        raise BuildError(f"site.json: release_version must be x.y.z, not {version!r}")
    config["installer_file"] = f"TabScoreSync-{version}-Windows-x64-Setup.exe"
    config["installer_url"] = f"{config['repo_url']}/releases/download/v{version}/{config['installer_file']}"
    return config, strings, manual_nav


# The VST Compatible logo, as Steinberg provides it in the VST 3 SDK (resources/vst/README.md). Steinberg's usage
# guidelines ask for it on every page that refers to the product, in the page itself (a footer is not enough), at
# 15 x 10 mm or larger: 80 x 51 CSS px is 21 x 13.6 mm.
VST_LOGO = "VST_Compatible_Logo_Steinberg.svg"
VST_LOGO_SITE_PATH = f"assets/vst/{VST_LOGO}"
# The logo in the Markdown of the manual (a path into the repository, for GitHub): the whole <img> tag is replaced.
VST_LOGO_IN_MARKDOWN = re.compile(r'<img [^>]*src="(?:\.\./)+resources/vst/' + re.escape(VST_LOGO) + r'"[^>]*>')


def vst_logo_html(root: str, css_class: str) -> str:
    return (
        f'<p class="{css_class}"><img src="{root}{VST_LOGO_SITE_PATH}" alt="VST Compatible" width="80" height="51"></p>'
    )


def common_values(config: dict[str, str], strings: dict[str, dict[str, str]], lang: str, root: str) -> dict[str, str]:
    values = {**config, **{f"t.{k}": v for k, v in strings[lang].items()}, "root": root}
    # {{vst_logo}} places the logo inside a page (the home page: next to the claim in the hero).
    values["vst_logo"] = vst_logo_html(root, "vst-logo")
    return values


def vst_badge(body: str, root: str) -> str:
    """The logo at the top of a page that does not place it itself (see VST_LOGO)."""
    return "" if VST_LOGO_SITE_PATH in body else vst_logo_html(root, "vst-logo vst-badge")


def write_page(
    out_dir: Path,
    page_path: PurePosixPath,
    template: str,
    values: dict[str, str],
    source: str,
) -> None:
    text = substitute(template, values, source)
    target = out_dir / page_path
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(text, encoding="utf-8", newline="\n")


def build(out_dir: Path, draft: bool) -> int:
    config, strings, manual_nav = load_config()
    template = (SITE_DIR / "template.html").read_text(encoding="utf-8")

    if out_dir.exists():
        shutil.rmtree(out_dir)
    out_dir.mkdir(parents=True)
    shutil.copytree(SITE_DIR / "assets", out_dir / "assets", ignore=shutil.ignore_patterns("README.md"))
    # The favicon is the app icon's own 24 px drawing (resources/icon/README.md). The logos in assets/brand/ show the
    # same icon next to the wordmark.
    shutil.copyfile(ICON_DIR / "TabScoreSync-24.svg", out_dir / "assets" / "favicon.svg")
    (out_dir / "assets" / "vst").mkdir()
    shutil.copyfile(VST_DIR / VST_LOGO, out_dir / VST_LOGO_SITE_PATH)

    og = prepare_og_image(config, out_dir)
    records: list[PageRecord] = []
    count = 0

    # Site pages (HTML fragments with front matter).
    pages_dir = SITE_DIR / "pages"
    for source in sorted(pages_dir.rglob("*.html")):
        rel = PurePosixPath(source.relative_to(pages_dir).as_posix())
        meta, body = parse_front_matter(source.read_text(encoding="utf-8"), source)
        lang = meta.get("lang", "en")
        if lang not in LANGS:
            raise BuildError(f"{source}: unknown lang {lang!r}")
        # The 404 page is served at any URL, so it uses the absolute base path instead of relative links.
        root = config["base_path"] if rel.name == "404.html" else root_prefix(rel)
        values = common_values(config, strings, lang, root)
        body = apply_conditionals(body, config, str(rel), draft)
        body = apply_optional_images(body, rel.parent, out_dir, str(rel), draft)
        body = substitute(body, values, str(rel))
        if lang == "ja":
            body = join_cjk_lines(body)
        alt = meta.get("alt", "")
        robots = meta.get("robots", "")
        if robots not in ("", "noindex"):
            raise BuildError(f"{source}: unknown robots value {robots!r}")
        rec = PageRecord(
            rel, lang, meta["title"], meta.get("description", ""), PurePosixPath(alt) if alt else None, robots == ""
        )
        if rec.indexable and rec.alt is not None and not (pages_dir / rec.alt).is_file():
            raise BuildError(f"{source}: alt {alt!r} is not a page of the site")
        records.append(rec)
        page_values = {
            **values,
            "seo": seo_head(config, rec, og),
            "lang": lang,
            "title": html.escape(meta["title"]),
            "description": html.escape(meta.get("description", "")),
            "content": body,
            "body_class": meta.get("class", "page"),
            "alt_href": (root + alt) if alt else root + ("index.html" if lang == "ja" else "ja/index.html"),
            "vst_badge": vst_badge(body, root),
        }
        write_page(out_dir, rel, template, page_values, str(rel))
        count += 1

    # The manual. Its pictures (docs/manual/images/, shared by both languages) go to manual/images/, so that the
    # "../images/name.png" of a manual page works on GitHub and on the site alike.
    manual_images = MANUAL_DIR / "images"
    if manual_images.is_dir():
        shutil.copytree(manual_images, out_dir / "manual" / "images", ignore=shutil.ignore_patterns("README.md"))
    md = make_markdown()
    rendered: dict[str, dict[str, tuple[str, str]]] = {lang: {} for lang in LANGS}
    for lang in LANGS:
        for source in sorted((MANUAL_DIR / lang).glob("*.md")):
            title, body = render_manual_page(md, source)
            if lang == "ja":
                body = join_cjk_lines(body)
            rendered[lang][source.stem] = (title, body)
    check_manual_nav(manual_nav, rendered)
    for lang in LANGS:
        other = "ja" if lang == "en" else "en"
        for stem, (title, body) in rendered[lang].items():
            rel = PurePosixPath("manual", lang, stem + ".html")
            root = root_prefix(rel)
            values = common_values(config, strings, lang, root)
            body = VST_LOGO_IN_MARKDOWN.sub(lambda _: vst_logo_html(root, "vst-logo vst-badge"), body)
            if stem != "index":
                nav_html = manual_nav_html(manual_nav, rendered[lang], stem, lang, strings[lang])
                body = re.sub(r"(</h1>)", lambda m: m.group(1) + nav_html, body, count=1)
            alt_exists = stem in rendered[other]
            rec = PageRecord(
                rel,
                lang,
                title if stem == "index" else f"{title} – {strings[lang]['manual_title_suffix']}",
                strings[lang]["manual_description"],
                PurePosixPath("manual", other, stem + ".html") if alt_exists else None,
                True,
            )
            records.append(rec)
            suffix = strings[lang]["manual_title_suffix"]
            page_values = {
                **values,
                "seo": seo_head(config, rec, og),
                "lang": lang,
                "title": html.escape(title if stem == "index" else f"{title} – {suffix}"),
                "description": html.escape(strings[lang]["manual_description"]),
                # The manual's own text may contain "{{"; it is inserted after the substitution of the template.
                "content": "\x00CONTENT\x00",
                "body_class": "manual",
                "alt_href": f"../{other}/{stem}.html" if alt_exists else f"../{other}/index.html",
                "vst_badge": vst_badge(body, root),
            }
            text = substitute(template, page_values, str(rel)).replace("\x00CONTENT\x00", body)
            target = out_dir / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text(text, encoding="utf-8", newline="\n")
            count += 1

    # /manual/ itself goes to the English contents.
    redirect = (
        '<!doctype html><html lang="en"><head><meta charset="utf-8"><title>TabScoreSync manual</title>'
        '<meta http-equiv="refresh" content="0; url=en/index.html">'
        f'<link rel="canonical" href="{page_url(config, PurePosixPath("manual/en/index.html"))}">'
        '</head><body><main><p><a href="en/index.html">English</a> · <a href="ja/index.html">日本語</a></p>'
        + vst_logo_html("../", "vst-logo")
        + "</main></body></html>\n"
    )
    (out_dir / "manual" / "index.html").write_text(redirect, encoding="utf-8", newline="\n")

    (out_dir / "sitemap.xml").write_text(build_sitemap(config, records), encoding="utf-8", newline="\n")

    check_links(out_dir, skip={"404.html"})
    check_seo(out_dir, config, records)
    check_vst_logo(out_dir, skip=set())
    print(f"built {count} pages into {out_dir} ({len(warnings)} warning(s))")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", type=Path, default=REPO_DIR / "build" / "site", help="output folder (replaced)")
    parser.add_argument("--draft", action="store_true", help="show placeholders for missing images and links")
    args = parser.parse_args()
    out = args.out.resolve()
    if out == REPO_DIR or REPO_DIR.is_relative_to(out) or out in (SITE_DIR, MANUAL_DIR):
        print(f"error: refusing to replace {out}", file=sys.stderr)
        return 2
    try:
        return build(out, args.draft)
    except BuildError as error:
        print(f"::error::{error}" if IN_ACTIONS else f"error: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
