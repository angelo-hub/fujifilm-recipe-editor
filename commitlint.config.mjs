// Commit messages follow Conventional Commits (https://www.conventionalcommits.org).
// Checked by the commit-msg hook (lefthook.yml).
export default {
  extends: ['@commitlint/config-conventional'],
  rules: {
    'type-enum': [
      2,
      'always',
      [
        'build',
        'chore',
        'ci',
        'deps',
        'docs',
        'feat',
        'fix',
        'perf',
        'refactor',
        'revert',
        'style',
        'test',
      ],
    ],
    // Bodies carry explanations, logs and co-author trailers; do not wrap them.
    'body-max-line-length': [0],
    'footer-max-line-length': [0],
  },
}
