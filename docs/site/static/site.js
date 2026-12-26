const messages = JSON.parse(document.querySelector('#messages').textContent);
for (const menu of document.querySelectorAll('.bar details')) {
  document.addEventListener('click', event => {
    if (!menu.contains(event.target) || event.target.closest('a')) menu.open = false;
  });
  document.addEventListener('keydown', event => {
    if (event.key === 'Escape' && menu.open) {
      menu.open = false;
      menu.querySelector('summary').focus();
    }
  });
}

// The two side panels become expandable menus on small screens.
const compact = matchMedia('(max-width: 1020px)');
const menus = document.querySelectorAll('.navs details');
function resetMenus() {
  menus.forEach(menu => { menu.open = !compact.matches; });
  if (!compact.matches) {
    const current = document.querySelector('.sidebar [aria-current]');
    if (current.getBoundingClientRect().bottom > innerHeight) {
      current.scrollIntoView({ block: 'nearest' });
    }
  }
}
resetMenus();
compact.addEventListener('change', resetMenus);
document.addEventListener('click', event => {
  if (!compact.matches) return;
  for (const menu of menus) {
    if (!menu.contains(event.target) || event.target.closest('a')) menu.open = false;
  }
});

const toc = [...document.querySelectorAll('.contents nav a')];
const headings = toc.map(link => document.getElementById(link.hash.slice(1)));
const switches = [...document.querySelectorAll('.bar details a')].map(link => ({
  link,
  sections: link.hasAttribute('data-sections') ? new Set(link.dataset.sections.split(' ')) : null,
}));
for (const heading of headings) {
  const anchor = document.createElement('a');
  anchor.textContent = '#';
  anchor.href = '#' + heading.id;
  anchor.setAttribute('aria-label', messages.anchor.replace('{heading}', heading.textContent));
  heading.append(anchor);
}
function updateSection() {
  const margin = compact.matches ? 118 : 96; // Match scroll-margin-top in site.css.
  let index = headings.findLastIndex(heading => heading.getBoundingClientRect().top <= margin + 12);
  if (window.scrollY + window.innerHeight >= document.documentElement.scrollHeight - 2) {
    // A deep link near the end may hit the scroll limit before reaching the header.
    const target = toc.findIndex(link => link.hash === location.hash);
    if (target >= 0 && headings[target].getBoundingClientRect().top >= margin - 1) index = target;
    else if (window.scrollY > 0) index = toc.length - 1;
  }
  // Follow the visible section after manual scrolling. Keep the introduction fragment-free.
  for (const { link, sections } of switches) {
    // Older versions can lack this heading or even the entire guide.
    const hash = index >= 0 && (!sections || sections.has(headings[index].id)) ? toc[index].hash : '';
    if (link.hash !== hash) link.hash = hash;
  }
  toc.forEach((link, i) => {
    if (i === Math.max(index, 0)) link.setAttribute('aria-current', 'location');
    else link.removeAttribute('aria-current');
  });
}
updateSection();
window.addEventListener('scroll', updateSection);
window.addEventListener('resize', updateSection);
window.addEventListener('hashchange', updateSection);

let timeout;
async function copy(getText, confirmation) {
  const notice = document.querySelector('#notice');
  try {
    await navigator.clipboard.writeText(await getText());
    notice.textContent = confirmation;
  } catch {
    notice.textContent = messages.clipboard;
  }
  clearTimeout(timeout);
  timeout = setTimeout(() => { notice.textContent = ''; }, 2600);
}
for (const snippet of document.querySelectorAll('.snippet')) {
  const button = document.querySelector('#copy-template').content.firstElementChild.cloneNode(true);
  if (snippet.dataset.lang === 'text') {
    button.title = messages.copyPrompt;
    button.setAttribute('aria-label', button.title);
    button.append(messages.copyPrompt);
  }
  button.onclick = () => copy(() => snippet.querySelector('code').textContent.trimEnd(),
                              snippet.dataset.lang === 'text' ? messages.copiedPrompt : messages.copiedCode);
  snippet.append(button);
}
const copyPage = document.querySelector('#copy-page');
copyPage.hidden = false;
copyPage.onclick = () => copy(async () => {
  const response = await fetch(document.querySelector('link[type="text/markdown"]').href);
  if (!response.ok) throw Error(response.status);
  return response.text();
}, messages.copiedPage);

// The search index stays local and is only fetched on the first search.
const dialog = document.querySelector('dialog');
const input = dialog.querySelector('input');
const results = dialog.querySelector('#results');
const search = document.querySelector('#search');
const cjkRun = /[\p{Script=Han}\p{Script=Hiragana}\p{Script=Katakana}ー]+/gu;
let sections;
function showMessage(message) {
  const paragraph = document.createElement('p');
  paragraph.textContent = message;
  results.replaceChildren(paragraph);
}
function showResults() {
  if (!sections) return;
  // Treat GPU使用率 and GPU 使用率 as the same two search terms.
  const query = input.value.toLowerCase();
  const words = query.replace(cjkRun, ' $& ').trim().split(/\s+/);
  // Inline Markdown links can introduce spaces in the middle of a phrase.
  const searchField = query.match(cjkRun)
    ? value => value.toLowerCase().replace(/\s+/g, '')
    : value => value.toLowerCase();
  results.replaceChildren();
  const matches = [];
  for (const section of sections) {
    const title = searchField(section.title);
    const heading = searchField(section.heading);
    const text = searchField(section.text);
    const scores = words.map(word => title.includes(word) ? 5 : heading.includes(word) ? 4 : text.includes(word) ? 1 : 0);
    if (scores.includes(0) || (!words[0] && heading)) continue;
    matches.push({ section, score: scores.reduce((a, b) => a + b) + (heading ? 0 : 1) });
  }
  matches.sort((a, b) => b.score - a.score);
  for (const { section } of matches.slice(0, 16)) {
    const link = document.createElement('a');
    link.href = section.url;
    link.textContent = section.title + (section.heading ? '  ›  ' + section.heading : '');
    link.onclick = () => dialog.close();
    results.append(link);
  }
  if (matches.length) results.firstChild.className = 'active';
  else showMessage(messages.empty);
  results.scrollTop = 0;
}
async function openSearch() {
  dialog.showModal();
  input.focus();
  input.select();
  if (!sections) {
    showMessage(messages.loading);
    try {
      const response = await fetch(search.dataset.index);
      if (!response.ok) throw Error(response.status);
      sections = await response.json();
    } catch {
      showMessage(messages.unavailable);
      return;
    }
  }
  showResults();
}
search.hidden = false;
search.onclick = openSearch;
input.oninput = showResults;
dialog.querySelector('button').onclick = () => dialog.close();
dialog.onclick = event => { if (event.target === dialog) dialog.close(); };
input.onkeydown = event => {
  if (event.isComposing) return;
  const current = results.querySelector('.active');
  if (!current) return;
  if (event.key === 'Enter') current.click();
  if (!['ArrowDown', 'ArrowUp'].includes(event.key)) return;
  event.preventDefault();
  const next = event.key === 'ArrowDown' ? current.nextElementSibling : current.previousElementSibling;
  if (next) {
    current.className = '';
    next.className = 'active';
    next.scrollIntoView({ block: 'nearest' });
  }
};
document.addEventListener('keydown', event => {
  if (event.key === 'Escape' && !dialog.open) resetMenus();
  if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === 'k') {
    event.preventDefault();
    if (dialog.open) dialog.close();
    else openSearch();
  }
});
