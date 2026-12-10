// Validates a status document against the page that shows it.
//
//   node validate-status.js <status-page.html> <current.json>
//
// It runs the page's own script on the document, with a stand-in for the
// browser, and fails if the script throws, a field has the wrong shape, or the
// document breaks one of the skill's rules that can be checked from it alone.
const fs = require('fs');

const [pagePath, docPath] = process.argv.slice(2);
if (!pagePath || !docPath) {
  console.error('usage: node validate-status.js <status-page.html> <current.json>');
  process.exit(2);
}
const doc = JSON.parse(fs.readFileSync(docPath, 'utf8'));
const errors = [];

const STATES = ['merged', 'needs-user', 'in-progress', 'not-started'];
const isHttps = (v) => typeof v === 'string' && v.startsWith('https://');
const isText = (v) => typeof v === 'string' && v.length > 0;

if (!isText(doc.headline) || doc.headline.length > 40) {
  errors.push('headline: the fixed title, at most 40 characters, never a summary');
}
if (!isText(doc.updated)) {
  errors.push('updated: when the document was written, as text');
}
if (!isHttps(String(doc.plan || '').split(' ')[0])) {
  errors.push('plan: the plan\'s https link first, then at most one sentence');
}
for (const key of ['your_move', 'waiting_on', 'next', 'cls', 'prs']) {
  if (!Array.isArray(doc[key])) {
    errors.push(`${key}: must be a list`);
    doc[key] = [];
  }
}
doc.your_move.forEach((item, i) => {
  if (!isText(item.text)) {
    errors.push(`your_move[${i}]: needs text`);
  }
  if (item.link !== undefined && item.link !== '' && !(isHttps(item.link) && isText(item.label))) {
    errors.push(`your_move[${i}]: a link is https and comes with a short label`);
  }
});
for (const key of ['waiting_on', 'next']) {
  doc[key].forEach((item, i) => {
    if (!isText(item)) {
      errors.push(`${key}[${i}]: must be a short sentence of text`);
    }
  });
}
const ids = new Set();
doc.cls.forEach((cl, i) => {
  if (!isText(cl.id) || ids.has(cl.id)) {
    errors.push(`cls[${i}]: needs an id of its own`);
  }
  ids.add(cl.id);
  if (!STATES.includes(cl.state)) {
    errors.push(`cls[${i}] (${cl.id}): state is one of ${STATES.join(', ')}`);
  }
  if (cl.pr !== undefined && cl.pr !== '' && !isHttps(cl.pr)) {
    errors.push(`cls[${i}] (${cl.id}): pr is an https link, or left out`);
  }
});
doc.prs.forEach((pr, i) => {
  if (!isText(pr.title) || !isText(pr.state)) {
    errors.push(`prs[${i}]: needs a title and a state`);
  }
  if (pr.link !== undefined && pr.link !== '' && !isHttps(pr.link)) {
    errors.push(`prs[${i}]: link is an https link, or empty while there is no PR`);
  }
});

// A change has one row: a station's PR is among the rows, and a row has no
// link only while a station that isn't merged has no PR.
const rowLinks = doc.prs.map((pr) => pr.link).filter(isText);
let stationsWithoutPr = 0;
doc.cls.forEach((cl, i) => {
  if (isText(cl.pr) && !rowLinks.includes(cl.pr)) {
    errors.push(`cls[${i}] (${cl.id}): its pr has no row in prs`);
  }
  if (!isText(cl.pr) && cl.state !== 'merged') {
    ++stationsWithoutPr;
  }
});
const rowsWithoutLink = doc.prs.length - rowLinks.length;
if (rowsWithoutLink > stationsWithoutPr) {
  errors.push(
    `prs: ${rowsWithoutLink} rows have no link, but only ${stationsWithoutPr} ` +
      'unmerged stations have no pr; a row left from before its PR opened?');
}

// A station needs the user exactly when something in Your move is theirs to
// do, so the two can't be out of step.
const needsUser = doc.cls.filter((cl) => cl.state === 'needs-user').length;
if (needsUser > 0 && doc.your_move.length === 0) {
  errors.push('a station needs the user, but Your move is empty');
}

// Run the page's script on the document.
const html = fs.readFileSync(pagePath, 'utf8');
const script = html.split('<script>')[1].split('</script>')[0];
const elements = {};
const document = { getElementById: (id) => elements[id] || (elements[id] = {}) };
const claude = {
  use: async () => ({
    doc: () => ({ onSnapshot: (ok) => ok({ exists: true, data: () => doc }) }),
  }),
};
process.on('unhandledRejection', (error) => {
  console.error(`The page's script failed on this document: ${error.message}`);
  process.exit(1);
});
new Function('document', 'claude', 'setTimeout', 'clearTimeout', script)(
    document, claude, setTimeout, clearTimeout);
setTimeout(() => {
  for (const id of ['headline', 'counts', 'strip', 'move', 'waiting', 'next', 'other', 'plan']) {
    if (elements[id] === undefined ||
        (elements[id].innerHTML === undefined && elements[id].textContent === undefined)) {
      errors.push(`the page didn't draw "${id}"`);
    }
  }
  if (errors.length > 0) {
    console.error(errors.join('\n'));
    process.exit(1);
  }
  const open = doc.cls.filter((cl) => cl.state !== 'merged').length;
  console.log(`ok: ${doc.your_move.length} in Your move, ${open} of ${doc.cls.length} stations open, ${doc.prs.length} PRs`);
}, 50);
