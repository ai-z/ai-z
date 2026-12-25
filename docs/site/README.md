# AI-Z website

From the repository root, use Python 3.10 or newer to build and preview the static site.

```sh
python3 -m venv build/docs-env
build/docs-env/bin/python -m pip install -r docs/site/requirements.txt
build/docs-env/bin/python docs/site/build.py
build/docs-env/bin/python -m http.server 8080 --bind 127.0.0.1 --directory build/site
```

Open the [homepage](http://127.0.0.1:8080/) or [documentation](http://127.0.0.1:8080/docs/). Rerun the build command after editing the site and refresh the browser. Serve the output at the root of the host so the links, search index and shared assets resolve correctly.

## Editing the site

- Edit the homepage in `landing.html` and `static/landing.css`. The homepage and docs share `base.html`, `static/shared.css` and the theme switcher.
- Edit the documentation in `docs/`, starting with `docs/index.md` for the overview. Register each published page in `NAV` in `build.py`. The first H1 supplies the title and H2 and H3 headings become section links and search entries.
- Use relative Markdown links between source files. The builder converts them to website routes and publishes Markdown for **Copy page**, **View Markdown** and `llms.txt`. Use fenced code blocks with a language, or `text` for copyable assistant prompts.
- Save terminal captures in `screenshots/`. Use real hardware readings for the homepage gallery and describe each image in `landing.html` for screen readers.
- The build checks local links, heading anchors and code block contents. Generated pages belong in the ignored build directory.

## Translating the documentation

English stays at [`/docs/`](http://127.0.0.1:8080/docs/). [Simplified Chinese](http://127.0.0.1:8080/docs/zh-CN/) and [Japanese](http://127.0.0.1:8080/docs/ja/) mirror the published guides under `docs/zh-CN/` and `docs/ja/`. Switching languages keeps you in the section you are reading, even after scrolling. Each language has its own search index, Markdown downloads and `llms.txt`. The product homepage remains in English.

1. Edit the English guide and the corresponding Markdown files in each language. Keep relative links between guides. Shared screenshot and preset paths need one extra `../` from a language directory.
2. Keep the English section ID on each translated H2 and H3. For example, translate `## Quick start` as `## 快速入门 {#quick-start}`. Use the English page's section links to find the IDs.
3. Preserve inline code, commands and executable samples. Translate the prose in fenced `text` prompts. Keep button names recognizable in the terminal UI.
4. Run the check below. After reviewing each translation, copy the reported English SHA-256 into that guide's entry in `docs/<lang>/sources.json` and rerun the check. The digest uses UTF-8 with normalized line endings.

```sh
build/docs-env/bin/python docs/site/build.py --check-translations
build/docs-env/bin/python -B docs/site/test_site.py
```

CI runs the tests, including a full build with translation checks. An ordinary preview or release build can still render partial translations. Missing guides link to English in both HTML and exported Markdown and are marked **(EN)** in navigation. The language menu and search index list only available translations.

CI also checks language switching and search in Chromium. To run those tests locally, install Playwright in the preview environment.

```sh
build/docs-env/bin/python -m pip install 'playwright>=1.49,<2'
build/docs-env/bin/python -m playwright install --only-shell chromium
build/docs-env/bin/python -B docs/site/test_browser.py
```

To add a language, copy `locales/en.json` to a file named for the language tag, translate the values including navigation and browser messages, then add the matching guide directory and `sources.json`. The builder discovers languages from these JSON files. Keep the `{heading}` placeholder in the link label.

## Release builds

The [Pages workflow](../../.github/workflows/deploy-apt-pages.yml) uses the site builder from the website checkout. The installation guide also comes from this checkout so new ways to install AI-Z can be documented between releases. The workflow passes `--release-source release-source --output public` to use the other guides, screenshots and dashboard presets from the commit that built the APT artifact. The version comes from the artifact's stable package indexes. For releases without `docs/index.md`, the homepage redirects to `/docs/` where the builder presents that release's README and available guides.

Each translation comes from the same checkout as its English guide. An older release can therefore offer the translated installation guide before translations of the other guides ship.

To publish installation changes after merging, run **Deploy APT repo (GitHub Pages)** from `master` with the currently published release tag in the `tag` field. This reuses the existing APT artifact. Merging a documentation change alone does not deploy the site.

The website shares its host with the APT repository. The builder writes alongside `dists/` and `pool/`. A local preview needs no APT files.
