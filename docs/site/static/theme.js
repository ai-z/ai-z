const theme = document.querySelector('#theme');
const root = document.documentElement;
theme.hidden = false;
theme.setAttribute('aria-pressed', root.dataset.theme === 'light');
theme.onclick = () => {
  if (root.dataset.theme) delete root.dataset.theme;
  else root.dataset.theme = 'light';
  theme.setAttribute('aria-pressed', root.dataset.theme === 'light');
  try { localStorage.setItem('aiz-theme', root.dataset.theme || 'dark'); } catch {}
};
