#include <iostream>
#include <fstream>
#include <string>
#include <windows.h>
#include <random>
#include <limits>
#include <climits>

using namespace std;

struct BankAccount {
    int accountNumber;
    int balance;
};

const wchar_t* MUTEX_NAME = L"Local\\BankMutex";
const wchar_t* SURNAME_FOLDER = L"Khokhlov";

HANDLE hMutex = NULL;
wstring accountPath;
wstring logPath;

wstring GetExeDirectory() {
    wchar_t buffer[MAX_PATH] = { 0 };
    GetModuleFileNameW(NULL, buffer, MAX_PATH);
    wstring fullPath(buffer);
    size_t pos = fullPath.find_last_of(L"\\/");
    if (pos != wstring::npos)
        return fullPath.substr(0, pos);
    return L".";
}

bool PathExists(const wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return (attr != INVALID_FILE_ATTRIBUTES);
}

void EnsureDirectory(const wstring& path) {
    if (!PathExists(path)) {
        CreateDirectoryW(path.c_str(), NULL);
    }
}

void InitPaths() {
    wstring exeDir = GetExeDirectory();
    wstring workDir = exeDir + L"\\" + SURNAME_FOLDER;
    EnsureDirectory(workDir);
    accountPath = workDir + L"\\account.bin";
    logPath = workDir + L"\\operations.log";
}

bool IsAccountValid(const BankAccount& account) {
    return account.accountNumber == 1110001 && account.balance >= 0;
}

bool CreateAccount() {
    BankAccount account = { 1110001, 10000 };
    ofstream file(accountPath, ios::binary | ios::trunc);
    if (!file) {
        wcout << L"Ошибка создания файла счета!\n";
        return false;
    }
    file.write(reinterpret_cast<const char*>(&account), sizeof(account));
    file.close();
    return true;
}

bool ReadAccount(BankAccount& account, bool abandoned) {
    if (!PathExists(accountPath)) {
        return CreateAccount() && ReadAccount(account, false);
    }
    ifstream file(accountPath, ios::binary);
    if (!file) {
        wcout << L"Ошибка открытия файла счета!\n";
        return false;
    }
    file.read(reinterpret_cast<char*>(&account), sizeof(account));
    bool correct = (file.gcount() == sizeof(account));
    file.close();
    if (!correct || !IsAccountValid(account)) {
        if (abandoned) {
            wcout << L"Обнаружены некорректные данные после WAIT_ABANDONED. Восстанавливаем счет.\n";
            if (!CreateAccount()) return false;
            account.accountNumber = 1110001;
            account.balance = 10000;
            return true;
        }
        wcout << L"Ошибка: данные банковского счета повреждены!\n";
        return false;
    }
    return true;
}

bool SaveAccount(const BankAccount& account) {
    ofstream file(accountPath, ios::binary | ios::trunc);
    if (!file) {
        wcout << L"Ошибка записи банковского счета!\n";
        return false;
    }
    file.write(reinterpret_cast<const char*>(&account), sizeof(account));
    file.flush();
    bool result = file.good();
    file.close();
    return result;
}

void WriteLog(DWORD pid, int startBalance, const string& operation,
    int amount, int endBalance, const string& status) {
    ofstream log(logPath, ios::app);
    if (!log) {
        wcout << L"Ошибка открытия файла журнала!\n";
        return;
    }
    log << pid << " | " << startBalance << " | " << operation << " | " << amount << " | " << endBalance << " | " << status << "\n";
    log.flush();
}

bool LockMutex(bool& abandoned) {
    DWORD result = WaitForSingleObject(hMutex, 3000);
    abandoned = false;
    if (result == WAIT_OBJECT_0) return true;
    if (result == WAIT_ABANDONED) {
        abandoned = true;
        wcout << L"Получен WAIT_ABANDONED. Проверка данных счета.\n";
        return true;
    }
    if (result == WAIT_TIMEOUT) {
        wcout << L"Время ожидания мьютекса истекло (3000 мс). Операция отменена.\n";
        return false;
    }
    if (result == WAIT_FAILED) {
        wcout << L"Ошибка ожидания мьютекса: " << GetLastError() << L"\n";
    }
    return false;
}

bool PerformOperation(const string& operation, int amount, bool showResult = true) {
    if (amount <= 0) {
        wcout << L"Сумма должна быть положительной!\n";
        return false;
    }
    bool abandoned = false;
    if (!LockMutex(abandoned)) return false;
    bool success = false;
    string status = "Ошибка";
    int startBalance = 0, endBalance = 0;
    do {
        BankAccount account;
        if (!ReadAccount(account, abandoned)) {
            status = "Ошибка чтения";
            break;
        }
        startBalance = account.balance;
        endBalance = startBalance;
        status = "OK";
        if (operation == "Пополнение") {
            long long newBal = static_cast<long long>(account.balance) + amount;
            if (newBal > INT_MAX) {
                status = "Ошибка: превышение INT_MAX";
            }
            else {
                account.balance = static_cast<int>(newBal);
                endBalance = account.balance;
                success = true;
            }
        }
        else if (operation == "Снятие") {
            if (amount > account.balance) {
                status = "Недостаточно средств";
            }
            else {
                account.balance -= amount;
                endBalance = account.balance;
                success = true;
            }
        }
        if (success) {
            if (!SaveAccount(account)) {
                endBalance = startBalance;
                status = "Ошибка записи файла";
                success = false;
            }
        }
        DWORD pid = GetCurrentProcessId();
        if (showResult) {
            cout << "\nPID: " << pid << " | " << operation << " | Сумма: " << amount << " | Было: " << startBalance << " | Стало: " << endBalance << " | " << status << "\n";
        }
        WriteLog(pid, startBalance, operation, amount, endBalance, status);
    } while (false);
    ReleaseMutex(hMutex);
    return success;
}

void ShowBalance() {
    bool abandoned = false;
    if (!LockMutex(abandoned)) return;
    BankAccount account;
    if (ReadAccount(account, abandoned)) {
        cout << "\nНомер счета: " << account.accountNumber << "\n";
        cout << "Текущий баланс: " << account.balance << " руб.\n";
    }
    ReleaseMutex(hMutex);
}

void Deposit() {
    int amount;
    cout << "Введите сумму пополнения: ";
    if (!(cin >> amount)) {
        wcout << L"Некорректный ввод!\n";
        cin.clear();
        cin.ignore((numeric_limits<streamsize>::max)(), '\n');
        return;
    }
    PerformOperation("Пополнение", amount);
}

void Withdraw() {
    int amount;
    cout << "Введите сумму снятия: ";
    if (!(cin >> amount)) {
        wcout << L"Некорректный ввод!\n";
        cin.clear();
        cin.ignore((numeric_limits<streamsize>::max)(), '\n');
        return;
    }
    PerformOperation("Снятие", amount);
}

void AutomaticOperations() {
    random_device rd;
    mt19937 gen(rd());
    uniform_int_distribution<int> amountDist(100, 1000);
    uniform_int_distribution<int> operationDist(0, 1);
    uniform_int_distribution<int> delayDist(100, 500);
    wcout << L"\nЗапуск автоматических операций (20 шт.)...\n";
    for (int i = 0; i < 20; i++) {
        int amount = amountDist(gen);
        string operation = (operationDist(gen) == 0) ? "Пополнение" : "Снятие";
        cout << "\n--- Операция " << i + 1 << " из 20 ---\n";
        PerformOperation(operation, amount);
        if (i < 19) Sleep(delayDist(gen));
    }
    wcout << L"\nАвтоматические операции завершены!\n";
}

void Menu() {
    int choice;
    do {
        cout << "\n========== БАНКОВСКИЙ ТЕРМИНАЛ ==========\n";
        cout << "1. Просмотр баланса\n";
        cout << "2. Пополнение счета\n";
        cout << "3. Снятие денежных средств\n";
        cout << "4. Автоматические операции (20 операций)\n";
        cout << "0. Выход\n";
        cout << "=========================================\n";
        cout << "Выберите действие: ";
        if (!(cin >> choice)) {
            wcout << L"Некорректный ввод!\n";
            cin.clear();
            cin.ignore((numeric_limits<streamsize>::max)(), '\n');
            continue;
        }
        switch (choice) {
        case 1: ShowBalance(); break;
        case 2: Deposit(); break;
        case 3: Withdraw(); break;
        case 4: AutomaticOperations(); break;
        case 0: wcout << L"Завершение работы программы.\n"; break;
        default: wcout << L"Неверный пункт меню!\n";
        }
    } while (choice != 0);
}

int main() {
    setlocale(LC_ALL, "Russian");
    InitPaths();
    hMutex = CreateMutexW(NULL, FALSE, MUTEX_NAME);
    if (hMutex == NULL) {
        wcout << L"Ошибка создания мьютекса! Код: " << GetLastError() << L"\n";
        return 1;
    }
    cout << "=========================================\n";
    cout << "       БАНКОВСКИЙ ТЕРМИНАЛ WINDOWS\n";
    cout << "=========================================\n";
    cout << "PID процесса: " << GetCurrentProcessId() << "\n";
    wcout << L"Файл счета: " << accountPath << L"\n";
    wcout << L"Файл лога:  " << logPath << L"\n";
    wcout << L"Мьютекс:    " << MUTEX_NAME << L"\n";
    bool abandoned = false;
    if (!LockMutex(abandoned)) {
        CloseHandle(hMutex);
        return 1;
    }
    BankAccount acc;
    bool ok = ReadAccount(acc, abandoned);
    ReleaseMutex(hMutex);
    if (!ok) {
        CloseHandle(hMutex);
        return 1;
    }
    Menu();
    CloseHandle(hMutex);
    return 0;
}