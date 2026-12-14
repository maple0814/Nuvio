const languageButton = document.getElementById('language');
const languageKey = 'nuvio-site-language';
const translations = [];

// Keep the Chinese text and screenshots in the document for first paint and offline use.
for (const [key, attribute] of Object.entries({
  'data-en': 'textContent',
  'data-en-label': 'aria-label',
  'data-en-alt': 'alt',
  'data-en-content': 'content',
  'data-en-src': 'src',
})) {
  for (const element of document.querySelectorAll(`[${key}]`)) {
    const chinese = attribute === 'textContent' ? element.textContent : element.getAttribute(attribute);
    translations.push({ element, attribute, chinese, english: element.getAttribute(key) });
  }
}

function setLanguage(language) {
  document.documentElement.lang = language;
  for (const { element, attribute, chinese, english } of translations) {
    const value = language === 'en' ? english : chinese;
    if (attribute === 'textContent') element.textContent = value;
    else element.setAttribute(attribute, value);
  }
}

try {
  if (localStorage.getItem(languageKey) === 'en') setLanguage('en');
} catch {
  // Language switching is also available when browser storage is disabled.
}

languageButton.hidden = false;
languageButton.addEventListener('click', () => {
  const language = document.documentElement.lang === 'en' ? 'zh-CN' : 'en';
  setLanguage(language);
  resetDock();
  try {
    localStorage.setItem(languageKey, language);
  } catch {
    // The current page keeps the selected language.
  }
});

const dock = document.querySelector('.dock');
const items = Array.from(dock.children);
const compact = matchMedia('(max-width: 700px)');
let visibleItems;
let selected;

function magnify(index) {
  if (index === selected) return;
  selected = index;
  dock.setAttribute('aria-valuenow', index + 1);
  dock.setAttribute('aria-valuetext', visibleItems[index].textContent);

  // Match the cosine falloff in src/dock_model.cpp, with a smaller peak on narrow screens.
  const gain = compact.matches ? 0.45 : 0.75;
  visibleItems.forEach((item, i) => {
    const distance = Math.min(Math.abs(i - index) / 2.35, 1);
    const weight = 0.5 + 0.5 * Math.cos(distance * Math.PI);
    item.style.setProperty('--scale', 1 + gain * weight);
    item.classList.toggle('active', i === index);
  });
}

function resetDock() {
  selected = null;
  for (const item of items) {
    item.classList.remove('active');
    item.style.removeProperty('--scale');
  }
  visibleItems = items.filter(item => !compact.matches || !item.classList.contains('optional'));
  dock.setAttribute('aria-valuemax', visibleItems.length);
  dock.setAttribute('aria-valuenow', 1);
  dock.setAttribute('aria-valuetext', visibleItems[0].textContent);
}

dock.setAttribute('role', 'slider');
dock.setAttribute('aria-valuemin', 1);
dock.tabIndex = 0;
resetDock();
document.querySelector('.hint').hidden = false;
compact.addEventListener('change', resetDock);

function previewAtPointer(event) {
  const index = visibleItems.findIndex(item => item.getBoundingClientRect().right >= event.clientX);
  magnify(index < 0 ? visibleItems.length - 1 : index);
}

dock.addEventListener('pointerdown', previewAtPointer);
dock.addEventListener('pointermove', previewAtPointer);
dock.addEventListener('pointerleave', resetDock);
dock.addEventListener('pointercancel', resetDock);
dock.addEventListener('blur', resetDock);
dock.addEventListener('focus', () => {
  if (dock.matches(':focus-visible')) magnify(0);
});
dock.addEventListener('keydown', event => {
  const last = visibleItems.length - 1;
  const index = selected ?? 0;
  switch (event.key) {
    case 'Home': magnify(0); break;
    case 'End': magnify(last); break;
    case 'ArrowLeft':
    case 'ArrowDown': magnify(Math.max(0, index - 1)); break;
    case 'ArrowRight':
    case 'ArrowUp': magnify(Math.min(last, index + 1)); break;
    case 'Escape': resetDock(); break;
    default: return;
  }
  event.preventDefault();
});

// On a small screen the previous screenshot can collapse above the tapped heading.
document.querySelector('.feature-options').addEventListener('change', event => {
  if (event.target.name !== 'feature') return;
  const label = event.target.labels[0];
  if (label.getBoundingClientRect().top < 0) label.scrollIntoView({ block: 'start' });
});
