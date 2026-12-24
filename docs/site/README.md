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
- Use relative Markdown links between source files. The builder converts them to website routes and publishes each original file for **Copy page**, **View Markdown** and `llms.txt`. Use fenced code blocks with a language, or `text` for copyable assistant prompts.
- Save terminal captures in `screenshots/`. Use real hardware readings for the homepage gallery and describe each image in `landing.html` for screen readers.
- The build checks local links, heading anchors and code block contents. Generated pages belong in the ignored build directory.

## Release builds

The [Pages workflow](../../.github/workflows/deploy-apt-pages.yml) uses the site builder from the website checkout. The installation guide also comes from this checkout so new ways to install AI-Z can be documented between releases. The workflow passes `--release-source release-source --output public` to use the other guides, screenshots and dashboard presets from the commit that built the APT artifact. The version comes from the artifact's stable package indexes. For releases without `docs/index.md`, the homepage redirects to `/docs/` where the builder presents that release's README and available guides.

To publish installation changes after merging, run **Deploy APT repo (GitHub Pages)** from `master` with the currently published release tag in the `tag` field. This reuses the existing APT artifact. Merging a documentation change alone does not deploy the site.

The website shares its host with the APT repository. The builder writes alongside `dists/` and `pool/`. A local preview needs no APT files.
