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
for (const heading of headings) {
  const anchor = document.createElement('a');
  anchor.textContent = '#';
  anchor.href = '#' + heading.id;
  anchor.setAttribute('aria-label', 'Link to ' + heading.textContent);
  heading.append(anchor);
}
function updateSection() {
  const offset = compact.matches ? 130 : 108;
  let index = headings.findLastIndex(heading => heading.getBoundingClientRect().top <= offset);
  if (window.scrollY + window.innerHeight >= document.documentElement.scrollHeight - 2) index = toc.length - 1;
  toc.forEach((link, i) => {
    if (i === Math.max(index, 0)) link.setAttribute('aria-current', 'location');
    else link.removeAttribute('aria-current');
  });
}
updateSection();
window.addEventListener('scroll', updateSection);
window.addEventListener('resize', updateSection);

let timeout;
async function copy(getText, label) {
  const notice = document.querySelector('#notice');
  try {
    await navigator.clipboard.writeText(await getText());
    notice.textContent = label + ' copied';
  } catch {
    notice.textContent = 'Clipboard unavailable. Select the text and copy it manually.';
  }
  clearTimeout(timeout);
  timeout = setTimeout(() => { notice.textContent = ''; }, 2600);
}
for (const snippet of document.querySelectorAll('.snippet')) {
  const button = document.querySelector('#copy-template').content.firstElementChild.cloneNode(true);
  if (snippet.dataset.lang === 'text') {
    button.title = 'Copy prompt';
    button.setAttribute('aria-label', button.title);
    button.append('Copy prompt');
  }
  button.onclick = () => copy(() => snippet.querySelector('code').textContent.trimEnd(),
                              snippet.dataset.lang === 'text' ? 'Prompt' : 'Code');
  snippet.append(button);
}
const copyPage = document.querySelector('#copy-page');
copyPage.hidden = false;
copyPage.onclick = () => copy(async () => {
  const response = await fetch(document.querySelector('link[type="text/markdown"]').href);
  if (!response.ok) throw Error(response.status);
  return response.text();
}, 'Markdown');

// The search index stays local and is only fetched on the first search.
const dialog = document.querySelector('dialog');
const input = dialog.querySelector('input');
const results = dialog.querySelector('#results');
const search = document.querySelector('#search');
let sections;
function showResults() {
  if (!sections) return;
  const words = input.value.toLowerCase().trim().split(/\s+/);
  results.replaceChildren();
  const matches = [];
  for (const section of sections) {
    const title = section.title.toLowerCase();
    const heading = section.heading.toLowerCase();
    const text = section.text.toLowerCase();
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
  else results.innerHTML = '<p>No results. Try another term.</p>';
  results.scrollTop = 0;
}
async function openSearch() {
  dialog.showModal();
  input.focus();
  input.select();
  if (!sections) {
    results.innerHTML = '<p>Loading documentation…</p>';
    try {
      const response = await fetch('/docs/search.json');
      if (!response.ok) throw Error(response.status);
      sections = await response.json();
    } catch {
      results.innerHTML = '<p>Search is unavailable. Reopen search to retry.</p>';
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
