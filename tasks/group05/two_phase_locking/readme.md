# Two Phase Locking

## Пререквизиты

* [Lock Manager](/tasks/group05/lock_manager.md)

## Задача

Реализуйте транзакции над хранилищем ключ-значение по протоколу Strong Strict 2PL (a.k.a. Rigorous 2PL).

## AsyncLockManager

`AsyncLockManager` связывает синхронный `LockManager` с корутинами:
* `Begin()` выдаёт новый уникальный ID типа `uint64_t` и регистрирует транзакцию.
* `Acquire()` запрашивает блокировку. При `kAcquired` операция завершается; при `kWait` корутина
  приостанавливается до получения блокировки; при `kAborted` выбрасывается `Deadlock`.
  Ожидание не должно блокировать поток или постоянно повторять запрос к `LockManager`.
* `End()` вызывает `LockManager::EndTransaction` и ставит в очередь планировщика только
  корутины транзакций из возвращённого списка. Они продолжат работу при следующем запуске
  планировщика.
* `ActiveCount()` возвращает число начатых, но ещё не завершённых транзакций;
  `WaitingCount()` - число транзакций, ещё ожидающих выдачи блокировки.
* `GetStatistics()` возвращает накопленные счётчики: `requests` - число запросов к `LockManager`,
  `waits` - число ответов `kWait`, `deadlocks` - число ответов `kAborted`.
  Пробуждение корутины не считается новым запросом.

## Как выглядит транзакция

```cpp
using namespace db::concurrency::two_pl;

db::coro::Task<void> Transfer(AsyncLockManager& locks, IStorage& storage) {
  auto tx = MakeTransaction(locks, storage);
  std::exception_ptr error;
  try {
    auto a = co_await tx->ReadForUpdate(db::FromStr("a"));
    auto b = co_await tx->ReadForUpdate(db::FromStr("b"));
    auto balance_a = std::stoll(db::ToStr(a.value()));
    auto balance_b = std::stoll(db::ToStr(b.value()));
    co_await tx->Write(db::FromStr("a"), db::FromStr(std::to_string(balance_a - 1)));
    co_await tx->Write(db::FromStr("b"), db::FromStr(std::to_string(balance_b + 1)));
    co_await tx->Commit();
    co_return;
  } catch (...) {
    error = std::current_exception();
  }
  co_await tx->Abort();
  std::rethrow_exception(error);
}
```

Предполагается, что если какое чтение/запись происходит неуспешно (например, из-за дедлока), необходимо при обработке исключения вызвать `Abort` и прокинуть его дальше.
Если саму команду `Abort` не удается завершить успешно (например, из-за отказа диска или еще каких-то причин), можно (и нужно) падать.

При выполнении `Abort` выполните операции, обратные вашим записям. Блокировки отпускайте только после выполнения всех обратных операций.

Перед выполнением изучите папку `db/coroutine/`, содержащую примитивы для корутин;

## Планировщик и тесты

```cpp
db::coro::Scheduler scheduler;
AsyncLockManager locks(scheduler);
MemoryStorage storage(scheduler, {
    {db::FromStr("a"), db::FromStr("100")},
    {db::FromStr("b"), db::FromStr("100")},
});
scheduler.Spawn(Transfer(locks, storage));
scheduler.Spawn(Transfer(locks, storage));
scheduler.Run();
```

* `RunOne()` выполняет одну готовую корутину до следующей передачи управления.
* `RunUntilIdle() / Run()` выполняет готовые корутины, пока такие существуют.

Все обращения к планировщику, событиям, менеджеру блокировок и хранилищу выполняются
на одном потоке. Вызовы `Run*` не должны быть вложенными.
Все задачи должны завершиться до уничтожения используемых ими объектов.
Каждый `Task` передаётся в `Spawn` или `co_await` ровно один раз.
