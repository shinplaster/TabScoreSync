# The TabScoreSync web site

The public site at <https://shinplaster.github.io/TabScoreSync/> is built from this folder and the user manual
(`docs/manual/`), and deployed to GitHub Pages by `.github/workflows/pages.yml` on every push to `main` that changes
them. Only the build output is published; nothing else in the repository is.

| Path | What |
| --- | --- |
| `build.py` | The generator: renders the pages and the manual, copies the assets, checks every internal link and anchor |
| `requirements.txt` | The Markdown renderer (markdown-it-py, CommonMark like GitHub), pinned with hashes |
| `site.json` | Links and values used by the pages (store links, prices, support address), the texts of the frame, `manual_nav`, the tree of the manual (see below), the values for search engines (`og_image`, `google_site_verification`, `bing_site_verification`; see "Search engines"), and `release_version` (see "The Download buttons") |
| `template.html` | The frame of every page (header, navigation, footer) |
| `pages/` | The home, privacy, thank-you and 404 pages in English, and in Japanese under `pages/ja/` |
| `assets/` | The stylesheet, the logos (`assets/brand/`) and images (see `assets/images/README.md`). The favicon is copied from `resources/icon/svg/` and the VST Compatible logo from `resources/vst/` |

Output layout: `index.html` and `ja/index.html` (home, with the sections `#features` (in three groups: `#features-both`, `#features-plugin`, `#features-standalone`), `#download`, `#buy`,
`#support`, `#legal`), `privacy.html`, `thanks.html` (the success page of the Polar checkout), the same under `ja/`,
`manual/en/*.html` and `manual/ja/*.html` (one page per Markdown file), `404.html` and `sitemap.xml`. The app's **Buy...** opens
`https://shinplaster.github.io/TabScoreSync/#buy`, so keep that section.

## The Download buttons

The Download buttons (home and thank-you pages) link the Windows installer itself, not the release page.
`build.py` makes `{{installer_url}}` and `{{installer_file}}` from `release_version` in `site.json`
(`releases/download/vX.Y.Z/TabScoreSync-X.Y.Z-Windows-x64-Setup.exe`). The file name has the version in it, so
GitHub's `releases/latest/download/<file>` address cannot be used. After a new release is published, change
`release_version` in a pull request of its own, and not before: until the release exists the link is broken.

## The structure of the manual

The manual has two top-level parts, "Use as a DAW plug-in" and "Use as a standalone app", between a "Getting started"
part and a "Both versions" part (display, troubleshooting, help, licence, release notes). The tree is `manual_nav` in
`site.json` (sections with a title in each language and a list of pages by file name without `.md`). `build.py`
shows the pages of the section under the title of each manual page, and stops with an error when a page is in no
section or in two, when a listed page is missing in one language, or when `index.md` (the contents, written by hand)
does not link to a listed page. A new manual page therefore needs: the Markdown file in `docs/manual/en/` and `ja/`,
an entry in `manual_nav`, and a line in both `index.md`.

## Search engines

`build.py` gives every page what search engines and link previews need, in the `{{seo}}` place of `template.html`:
`<link rel="canonical">` (the absolute URL; a folder's `index.html` is written as the folder, as in
`https://shinplaster.github.io/TabScoreSync/ja/`), `hreflang` alternates for the English/Japanese pair (with `x-default`
= English) where both exist, Open Graph tags and `twitter:card`. The two home pages also get JSON-LD
(`SoftwareApplication`; no price, because the site shows none). `sitemap.xml` at the site root lists every page that may
be indexed, with the same hreflang pairs. A page with `robots: noindex` in its front matter (`404.html`, `thanks.html`)
gets only that directive and is not in the sitemap. The build checks that the pairs are reciprocal, that every
indexable page has its own canonical URL and is in the sitemap, and that every URL in the sitemap is a built page.

- `robots.txt` cannot be served: a project site lives under `/TabScoreSync/`, and `robots.txt` only works at the root
  of the host (`shinplaster.github.io`, which is not ours). The sitemap is submitted in the search engines' webmaster
  tools instead.
- `og_image` in `site.json` is the 1200 x 630 PNG shown in link previews (`assets/brand/og-image.png`, under
  `site/assets/`); the tags carry its real size and `twitter:card` is `summary_large_image`. If the file is missing, the
  build warns and uses the square app icon with `twitter:card=summary`.
- `google_site_verification` and `bing_site_verification` hold the `content` value of the verification `<meta>` tag
  that Google Search Console and Bing Webmaster Tools give. When one is not empty, the home pages emit
  `<meta name="google-site-verification">` / `<meta name="msvalidate.01">`. The Google value is set; the Bing value is empty.

## Build locally

```sh
python -m venv .venv
.venv/bin/pip install --require-hashes --only-binary :all: --no-deps -r site/requirements.txt   # Windows: .venv\Scripts\pip
.venv/bin/python site/build.py                 # output in build/site/
.venv/bin/python site/build.py --draft         # placeholders for missing images and links
python -m http.server 8000 --directory build/site
```

## Writing pages

- A page in `pages/` starts with front matter (`title`, `description`, `lang`, `alt` = the same page in the other
  language, `class`) and holds the HTML of the main area.
- `{{key}}` inserts a value from `site.json`; `{{t.key}}` a text of the page's language; `{{root}}` the relative path
  to the site root.
- `<!--if:key-->...<!--else-->...<!--endif-->` shows the first part when the value in `site.json` is not empty.
- `<!--image:assets/images/name.png|alt text|caption-->` shows the image only if the file exists.
  Such a picture opens enlarged when it is clicked or opened with Enter or Space (`assets/lightbox.js`, loaded on every
  page; Esc, a click or the close button closes it).
- Every page shows the VST Compatible logo, as Steinberg's usage guidelines ask (in the page itself; the footer
  alone is not enough). `{{vst_logo}}` places it in a page (the home pages: in the hero, next to the VST 3 claim);
  any other page, the manual included, gets it at the top right. Keep it at 80 px wide or more (15 x 10 mm minimum).
- In the manual, links between the Markdown files (`install.md#anchor`) become links between the pages; HTML comments
  (the `TODO` notes) are left out. Pictures of the manual live in `docs/manual/images/` (shared by both languages) and
  are linked as `../images/name.png`; they are copied to `manual/images/`. They are screenshots of the released app
  (the plug-in in a DAW and the standalone app at 100 % display scaling), taken only with scores that may be shown
  publicly (the fixtures in `tests/fixtures/`). `scorerender --manual-screenshots` draws rough practice pictures from
  app components; do not write its output over the screenshots in `docs/manual/images/`.

GitHub Pages needs a public repository on the free plan, so the workflow does nothing while the repository is
private. After the repository is made public, set Settings > Pages > Source to "GitHub Actions" (or
`gh api -X POST repos/shinplaster/TabScoreSync/pages -f build_type=workflow`) and run the workflow once
(`gh workflow run pages.yml --ref main`).
