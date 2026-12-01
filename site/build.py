# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster
"""Build the public web site (GitHub Pages) of TabScoreSync.

The output contains only what is meant to be published:
  - the landing, privacy and thank-you pages (site/pages/, English and Japanese),
  - the user manual, rendered from docs/manual/<lang>/*.md,
  - the files in site/assets/.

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
import unicodedata
from html.parser import HTMLParser
from pathlib import Path, PurePosixPath
from urllib.parse import unquote

from markdown_it import MarkdownIt

SITE_DIR = Path(__file__).resolve().parent
REPO_DIR = SITE_DIR.parent
MANUAL_DIR = REPO_DIR / "docs" / "manual"
ICON_DIR = REPO_DIR / "resources" / "icon" / "svg"
VST_DIR = REPO_DIR / "resources" / "vst"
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
# Build


def load_config() -> tuple[dict[str, str], dict[str, dict[str, str]], list[dict[str, object]]]:
    data = json.loads((SITE_DIR / "site.json").read_text(encoding="utf-8"))
    strings = data.pop("strings")
    manual_nav = data.pop("manual_nav")
    config = {key: str(value) for key, value in data.items() if not key.startswith("_")}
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
        page_values = {
            **values,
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
            suffix = strings[lang]["manual_title_suffix"]
            page_values = {
                **values,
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
        '<meta http-equiv="refresh" content="0; url=en/index.html"><link rel="canonical" href="en/index.html">'
        '</head><body><main><p><a href="en/index.html">English</a> · <a href="ja/index.html">日本語</a></p>'
        + vst_logo_html("../", "vst-logo")
        + "</main></body></html>\n"
    )
    (out_dir / "manual" / "index.html").write_text(redirect, encoding="utf-8", newline="\n")

    check_links(out_dir, skip={"404.html"})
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
