# Участие в разработке

## Локальная проверка

Перед отправкой изменений выполните:

```bash
bash -n setup.sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DSUPPORT_BOT_WERROR=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

## Pull request

1. Создайте отдельную ветку.
2. Делайте небольшие тематические коммиты.
3. Не добавляйте `.env`, базы SQLite, токены и другие секреты.
4. Опишите назначение изменения и способ проверки.
5. Убедитесь, что GitHub Actions завершился успешно.

Для ошибок используйте шаблон bug report, для предложений — feature request.
