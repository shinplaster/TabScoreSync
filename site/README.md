# The TabScoreSync web site

The public site at <https://shinplaster.github.io/TabScoreSync/> is built from this folder and the user manual
(`docs/manual/`), and deployed to GitHub Pages by `.github/workflows/pages.yml` on every push to `main` that changes
them. Only the build output is published; nothing else in the repository is.

| Path | What |
| --- | --- |
| `build.py` | The generator: renders the pages and the manual, copies the assets, checks every internal link and anchor |
| `requirements.txt` | The Markdown renderer (markdown-it-py, CommonMark like GitHub), pinned with hashes |
| `site.json` | Links and values used by the pages (store links, prices, support address) and the texts of the frame |
| `template.html` | The frame of every page (header, navigation, footer) |
| `pages/` | The home, privacy, thank-you and 404 pages in English, and in Japanese under `pages/ja/` |
| `assets/` | The stylesheet and images (see `assets/images/README.md`); the favicon is taken from `resources/icon/svg/` |

Output layout: `index.html` and `ja/index.html` (home, with the sections `#features`, `#download`, `#buy`,
`#support`, `#legal`), `privacy.html`, `thanks.html` (the success page of the Polar checkout), the same under `ja/`,
`manual/en/*.html` and `manual/ja/*.html` (one page per Markdown file), and `404.html`. The app's **Buy...** opens
`https://shinplaster.github.io/TabScoreSync/#buy`, so keep that section.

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
- In the manual, links between the Markdown files (`install.md#anchor`) become links between the pages; HTML comments
  (the `TODO` notes) are left out.

GitHub Pages needs a public repository on the free plan, so the workflow does nothing while the repository is
private. After the repository is made public, set Settings > Pages > Source to "GitHub Actions" (or
`gh api -X POST repos/shinplaster/TabScoreSync/pages -f build_type=workflow`) and run the workflow once
(`gh workflow run pages.yml --ref main`).
