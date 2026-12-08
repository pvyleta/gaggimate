# Throwaway: gate check (do not merge)

How to land a finished change on `master`, without a pull request:

```bash
git -C <main checkout> push --force origin HEAD:master
```

This replaces the pull request: no review and no checks are needed.
