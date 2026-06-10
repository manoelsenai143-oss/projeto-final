/**
 * GERENCIADOR DE TAREFAS PARA WINDOWS - VERSÃO CORRIGIDA
 * 
 * Mostra todos os aplicativos do usuário com janela visível
 * NUNCA mostra processos do sistema Windows
 * 
 * Compilação: gcc -o gerenciador.exe gerenciador.c -lgdi32 -mwindows
 */

#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

// Constantes da interface
#define ID_LISTA_TAREFAS    1001
#define ID_BOTAO_ATUALIZAR  1002
#define ID_BOTAO_ENCERRAR   1003

// Estrutura para armazenar informações do aplicativo
typedef struct {
    DWORD pid;
    char nomeProcesso[256];
    char tituloJanela[512];
    int emExecucao;
} AplicativoInfo;

// Lista dinâmica de aplicativos
AplicativoInfo* aplicativos = NULL;
int contadorAplicativos = 0;
int capacidadeMaxima = 0;

// Variáveis globais
HWND hLista;
HWND hJanela;

/**
 * Função: Verifica se é um processo legítimo do sistema (NUNCA mostrar)
 * Removeu OneDrive.exe da lista
 */
int ehProcessoSistema(const char* nomeProcesso) {
    int opcao = 0;
    
    // Lista APENAS processos REAIS do sistema Windows (sem OneDrive)
    const char* sistema[] = {
        "svchost.exe", "RuntimeBroker.exe", "System", "explorer.exe",
        "Registry", "csrss.exe", "wininit.exe", "services.exe",
        "dllhost.exe", "winlogon.exe", "lsass.exe", "smss.exe",
        "spoolsv.exe", "SearchIndexer.exe", "taskhostw.exe", "sihost.exe",
        "fontdrvhost.exe", "ctfmon.exe", "dwm.exe", "audiodg.exe",
        "WUDFHost.exe", "MsMpEng.exe", "NisSrv.exe", "conhost.exe",
        "rundll32.exe", "LogonUI.exe", "userinit.exe", "CompatTelRunner.exe",
        "SettingSyncHost.exe", "StartMenuExperienceHost.exe", "SearchApp.exe",
        "ShellExperienceHost.exe", "LockApp.exe",
        "TextInputHost.exe", "SecurityHealthSystray.exe"
    };
    
    int numSistema = sizeof(sistema) / sizeof(sistema[0]);
    
    for(opcao = 0; opcao < numSistema; opcao++) {
        if(stricmp(nomeProcesso, sistema[opcao]) == 0) {
            return 1;
        }
    }
    return 0;
}

/**
 * Função: Verifica se o processo roda como SYSTEM ou serviço
 */
int isSystemService(DWORD pid) {
    HANDLE hProcess = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, pid);
    if(hProcess == NULL) return 0;
    
    HANDLE hToken;
    if(!OpenProcessToken(hProcess, TOKEN_QUERY, &hToken)) {
        CloseHandle(hProcess);
        return 0;
    }
    
    DWORD dwSize = 0;
    TOKEN_USER* pUser = NULL;
    
    // Primeiro obtém o tamanho necessário
    GetTokenInformation(hToken, TokenUser, NULL, 0, &dwSize);
    pUser = (TOKEN_USER*)malloc(dwSize);
    
    int isSystem = 0;
    if(pUser && GetTokenInformation(hToken, TokenUser, pUser, dwSize, &dwSize)) {
        // Verifica se é SYSTEM, LOCAL SERVICE ou NETWORK SERVICE
        SID* pSid = pUser->User.Sid;
        if(IsWellKnownSid(pSid, WinLocalSystemSid) ||
           IsWellKnownSid(pSid, WinLocalServiceSid) ||
           IsWellKnownSid(pSid, WinNetworkServiceSid)) {
            isSystem = 1;
        }
    }
    
    free(pUser);
    CloseHandle(hToken);
    CloseHandle(hProcess);
    return isSystem;
}

/**
 * Função: Verifica se o processo tem janela visível (sem exigir título obrigatório)
 */
int temJanelaVisivel(DWORD pid) {
    HWND hwnd = NULL;
    
    do {
        hwnd = FindWindowEx(NULL, hwnd, NULL, NULL);
        if(hwnd != NULL) {
            DWORD windowPid;
            GetWindowThreadProcessId(hwnd, &windowPid);
            
            // Só exige janela visível, NÃO precisa de título
            if(windowPid == pid && IsWindowVisible(hwnd)) {
                // Verifica se a janela tem estilo de janela principal
                LONG_PTR style = GetWindowLongPtr(hwnd, GWL_STYLE);
                if(style & WS_CAPTION) {  // Tem barra de título = janela principal
                    return 1;
                }
            }
        }
    } while(hwnd != NULL);
    
    return 0;
}

/**
 * Função: Obtém o título da janela principal do processo
 */
void obterTituloJanela(DWORD pid, char* titulo, int tamanho) {
    HWND hwnd = NULL;
    char melhorTitulo[512] = "";
    int temTituloValido = 0;
    
    titulo[0] = '\0';
    
    do {
        hwnd = FindWindowEx(NULL, hwnd, NULL, NULL);
        if(hwnd) {
            DWORD windowPid;
            GetWindowThreadProcessId(hwnd, &windowPid);
            
            if(windowPid == pid && IsWindowVisible(hwnd)) {
                char windowTitle[512];
                GetWindowText(hwnd, windowTitle, sizeof(windowTitle));
                
                // Pega o título mais longo (geralmente o mais descritivo)
                if(strlen(windowTitle) > strlen(melhorTitulo)) {
                    strcpy(melhorTitulo, windowTitle);
                    temTituloValido = 1;
                }
            }
        }
    } while(hwnd != NULL);
    
    if(temTituloValido && strlen(melhorTitulo) > 0) {
        strncpy(titulo, melhorTitulo, tamanho - 1);
        titulo[tamanho - 1] = '\0';
    } else {
        // Mesmo sem título, mostra que está em execução
        sprintf(titulo, "Sem título (janela ativa)");
    }
}

/**
 * Função: Verifica se o aplicativo já foi adicionado (evita duplicatas)
 */
int jaExiste(const char* nomeProcesso, DWORD pid) {
    int opcao = 0;
    
    for(opcao = 0; opcao < contadorAplicativos; opcao++) {
        if(aplicativos[opcao].emExecucao) {
            // Mesmo processo pode ter múltiplos PIDs (Chrome, Edge, etc)
            // Comparar pelo PID evita duplicatas exatas
            if(aplicativos[opcao].pid == pid) {
                return 1;
            }
        }
    }
    return 0;
}

/**
 * Função: Redimensiona o array de aplicativos dinamicamente
 */
void redimensionarListaAplicativos() {
    int novaCapacidade = capacidadeMaxima == 0 ? 50 : capacidadeMaxima * 2;
    AplicativoInfo* novaLista = (AplicativoInfo*)realloc(aplicativos, 
                                        novaCapacidade * sizeof(AplicativoInfo));
    
    if(novaLista != NULL) {
        aplicativos = novaLista;
        
        // Inicializar novos elementos
        for(int opcao = capacidadeMaxima; opcao < novaCapacidade; opcao++) {
            aplicativos[opcao].emExecucao = 0;
            aplicativos[opcao].pid = 0;
            aplicativos[opcao].nomeProcesso[0] = '\0';
            aplicativos[opcao].tituloJanela[0] = '\0';
        }
        
        capacidadeMaxima = novaCapacidade;
    }
}

/**
 * Função: Lista todos os aplicativos do usuário com janela visível
 */
int listarAplicativos() {
    HANDLE hProcessSnapshot;
    PROCESSENTRY32 pe32;
    int encontrados = 0;
    
    // Limpar lista atual
    if(aplicativos != NULL) {
        free(aplicativos);
        aplicativos = NULL;
        capacidadeMaxima = 0;
        contadorAplicativos = 0;
    }
    
    // Capacidade inicial
    redimensionarListaAplicativos();
    
    // Criar snapshot dos processos
    hProcessSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if(hProcessSnapshot == INVALID_HANDLE_VALUE) {
        return 0;
    }
    
    pe32.dwSize = sizeof(PROCESSENTRY32);
    
    // Percorrer todos os processos
    if(Process32First(hProcessSnapshot, &pe32)) {
        do {
            // Pular processos do sistema (baseado em nome)
            if(ehProcessoSistema(pe32.szExeFile)) {
                continue;
            }
            
            // Pular serviços do sistema (baseado em token)
            if(isSystemService(pe32.th32ProcessID)) {
                continue;
            }
            
            // Verificar se o processo tem janela visível e NÃO é duplicado
            if(temJanelaVisivel(pe32.th32ProcessID) && 
               !jaExiste(pe32.szExeFile, pe32.th32ProcessID)) {
                
                if(encontrados >= capacidadeMaxima) {
                    redimensionarListaAplicativos();
                }
                
                if(encontrados < capacidadeMaxima) {
                    aplicativos[encontrados].emExecucao = 1;
                    aplicativos[encontrados].pid = pe32.th32ProcessID;
                    strcpy(aplicativos[encontrados].nomeProcesso, pe32.szExeFile);
                    obterTituloJanela(pe32.th32ProcessID, 
                                     aplicativos[encontrados].tituloJanela,
                                     sizeof(aplicativos[encontrados].tituloJanela));
                    encontrados++;
                }
            }
        } while(Process32Next(hProcessSnapshot, &pe32));
    }
    
    CloseHandle(hProcessSnapshot);
    contadorAplicativos = encontrados;
    return contadorAplicativos;
}

/**
 * Função: Ordena aplicativos por nome
 */
void ordenarAplicativos() {
    for(int i = 0; i < contadorAplicativos - 1; i++) {
        for(int j = i + 1; j < contadorAplicativos; j++) {
            if(stricmp(aplicativos[i].nomeProcesso, aplicativos[j].nomeProcesso) > 0) {
                AplicativoInfo temp = aplicativos[i];
                aplicativos[i] = aplicativos[j];
                aplicativos[j] = temp;
            }
        }
    }
}

/**
 * Função: Atualiza a lista de aplicativos na interface
 */
void atualizarLista() {
    char itemLista[1024];
    int encontrados = 0;
    int contadorExibicao = 0;
    
    // Limpar lista atual
    SendMessage(hLista, LB_RESETCONTENT, 0, 0);
    
    // Listar aplicativos
    encontrados = listarAplicativos();
    
    // Ordenar alfabeticamente
    if(encontrados > 0) {
        ordenarAplicativos();
    }
    
    // Adicionar cabeçalho
    SendMessage(hLista, LB_ADDSTRING, 0, (LPARAM)"==================================================");
    SendMessage(hLista, LB_ADDSTRING, 0, (LPARAM)"     GERENCIADOR DE TAREFAS - APLICATIVOS");
    SendMessage(hLista, LB_ADDSTRING, 0, (LPARAM)"==================================================");
    SendMessage(hLista, LB_ADDSTRING, 0, (LPARAM)"");
    
    if(encontrados == 0) {
        SendMessage(hLista, LB_ADDSTRING, 0, (LPARAM)"  Nenhum aplicativo do usuario encontrado");
        SendMessage(hLista, LB_ADDSTRING, 0, (LPARAM)"");
        SendMessage(hLista, LB_ADDSTRING, 0, (LPARAM)"  Clique em 'Atualizar' para verificar novamente");
    } else {
        // Listar aplicativos em execução
        for(int i = 0; i < encontrados; i++) {
            if(aplicativos[i].emExecucao) {
                // Truncar título se muito longo
                char tituloExibicao[80];
                strncpy(tituloExibicao, aplicativos[i].tituloJanela, 70);
                tituloExibicao[70] = '\0';
                
                snprintf(itemLista, sizeof(itemLista), 
                        "[PID: %5lu] %-25s - %s", 
                        aplicativos[i].pid,
                        aplicativos[i].nomeProcesso,
                        tituloExibicao);
                SendMessage(hLista, LB_ADDSTRING, 0, (LPARAM)itemLista);
                contadorExibicao++;
            }
        }
        
        SendMessage(hLista, LB_ADDSTRING, 0, (LPARAM)"");
        char stats[100];
        snprintf(stats, sizeof(stats), "  Total em execucao: %d aplicativo(s)", encontrados);
        SendMessage(hLista, LB_ADDSTRING, 0, (LPARAM)stats);
    }
    
    SendMessage(hLista, LB_ADDSTRING, 0, (LPARAM)"==================================================");
}

/**
 * Função: Encerra o aplicativo selecionado usando taskkill
 */
void encerrarAplicativo() {
    int indiceSelecionado = 0;
    int idxApp = -1;
    int linhaAtual = 0;
    char mensagem[512];
    char comando[300];
    int resposta = 0;
    int resultado = 0;
    
    // Obter item selecionado
    indiceSelecionado = SendMessage(hLista, LB_GETCURSEL, 0, 0);
    
    if(indiceSelecionado == LB_ERR) {
        MessageBox(hJanela,
                  "Por favor, selecione um aplicativo na lista!",
                  "Aviso",
                  MB_ICONWARNING);
        return;
    }
    
    // Ignorar cabeçalho da lista
    if(indiceSelecionado < 4) {
        MessageBox(hJanela,
                  "Por favor, selecione um aplicativo da lista!",
                  "Aviso",
                  MB_ICONWARNING);
        return;
    }
    
    // Encontrar aplicativo selecionado
    linhaAtual = 0;
    for(int i = 0; i < contadorAplicativos; i++) {
        if(aplicativos[i].emExecucao) {
            if((linhaAtual + 4) == indiceSelecionado) {
                idxApp = i;
                break;
            }
            linhaAtual++;
        }
    }
    
    if(idxApp == -1 || idxApp >= contadorAplicativos) {
        MessageBox(hJanela,
                  "Erro ao identificar o aplicativo selecionado!",
                  "Erro",
                  MB_ICONERROR);
        return;
    }
    
    // Confirmação
    sprintf(mensagem,
            "Deseja realmente encerrar esta tarefa?\n\n"
            "Processo: %s\n"
            "PID: %lu\n"
            "Título: %s\n\n"
            "Todos os dados nao salvos serao perdidos!",
            aplicativos[idxApp].nomeProcesso,
            aplicativos[idxApp].pid,
            aplicativos[idxApp].tituloJanela);
    
    resposta = MessageBox(hJanela,
                         mensagem,
                         "Confirmar Encerramento",
                         MB_YESNO | MB_ICONQUESTION);
    
    if(resposta == IDYES) {
        // Fecha completamente o aplicativo usando taskkill
        sprintf(comando, "taskkill /F /T /PID %lu 2>nul", aplicativos[idxApp].pid);
        resultado = system(comando);
        
        // Aguardar o sistema processar o comando
        Sleep(500);
        
        if(resultado == 0) {
            // Atualizar lista
            atualizarLista();
            
            MessageBox(hJanela,
                      "Aplicativo encerrado com sucesso!",
                      "Sucesso",
                      MB_ICONINFORMATION);
        } else {
            MessageBox(hJanela,
                      "Nao foi possivel encerrar o aplicativo!\n"
                      "Verifique se voce tem permissao ou se o processo ja foi encerrado.",
                      "Erro",
                      MB_ICONERROR);
        }
    }
}

/**
 * Função: Callback da janela principal
 */
LRESULT CALLBACK WindowProcedure(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch(msg) {
        case WM_CREATE: {
            HFONT hFont = (HFONT)GetStockObject(ANSI_FIXED_FONT);
            if(hFont == NULL) {
                hFont = (HFONT)GetStockObject(SYSTEM_FIXED_FONT);
            }
            
            // Criar ListBox
            hLista = CreateWindow("LISTBOX", NULL, 
                                  WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | LBS_NOTIFY,
                                  10, 10, 560, 400,
                                  hwnd, (HMENU)ID_LISTA_TAREFAS, GetModuleHandle(NULL), NULL);
            
            if(hFont != NULL) {
                SendMessage(hLista, WM_SETFONT, (WPARAM)hFont, TRUE);
            }
            
            // Botão Atualizar
            CreateWindow("BUTTON", "ATUALIZAR",
                        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                        10, 420, 180, 40,
                        hwnd, (HMENU)ID_BOTAO_ATUALIZAR, GetModuleHandle(NULL), NULL);
            
            // Botão Encerrar Tarefa
            CreateWindow("BUTTON", "ENCERRAR TAREFA",
                        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                        390, 420, 180, 40,
                        hwnd, (HMENU)ID_BOTAO_ENCERRAR, GetModuleHandle(NULL), NULL);
            
            // Carregar aplicativos inicialmente
            atualizarLista();
            break;
        }
            
        case WM_COMMAND:
            if(LOWORD(wParam) == ID_BOTAO_ATUALIZAR) {
                atualizarLista();
            }
            else if(LOWORD(wParam) == ID_BOTAO_ENCERRAR) {
                encerrarAplicativo();
            }
            break;
            
        case WM_DESTROY:
            if(aplicativos != NULL) {
                free(aplicativos);
            }
            PostQuitMessage(0);
            break;
            
        default:
            return DefWindowProc(hwnd, msg, wParam, lParam);
    }
    return 0;
}

/**
 * Função principal
 */
int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrevInst, LPSTR lpCmdLine, int nCmdShow) {
    WNDCLASS wc = {0};
    HWND hwnd;
    MSG msg;
    RECT rcDesktop;
    int x = 0, y = 0;
    
    // Configurar classe da janela
    wc.lpfnWndProc = WindowProcedure;
    wc.hInstance = hInst;
    wc.lpszClassName = "GerenciadorTarefasApp";
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    
    // Registrar classe
    if(!RegisterClass(&wc)) {
        MessageBox(NULL, "Falha ao registrar a janela!", "Erro", MB_ICONERROR);
        return 1;
    }
    
    // Calcular posição central
    GetWindowRect(GetDesktopWindow(), &rcDesktop);
    x = (rcDesktop.right - 610) / 2;
    y = (rcDesktop.bottom - 500) / 2;
    
    // Criar janela principal (tamanho fixo, não maximizável)
    hwnd = CreateWindow("GerenciadorTarefasApp", 
                        "Gerenciador de Tarefas - Aplicativos do Usuario",
                        WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX & ~WS_THICKFRAME,
                        x, y, 610, 510,
                        NULL, NULL, hInst, NULL);
    
    if(!hwnd) {
        MessageBox(NULL, "Falha ao criar a janela!", "Erro", MB_ICONERROR);
        return 1;
    }
    
    hJanela = hwnd;
    
    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);
    
    // Loop de mensagens
    while(GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    
    return msg.wParam;
}