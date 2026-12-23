# Camada de adaptação da interface

A interface Studio usa identificadores próprios, sem alterar os
identificadores nem os atalhos originais do Krita.

```
Studio (XMLGUI, toolbar, futuros painéis)
    -> comando studio_* (QAction de apresentação)
    -> KisStudioCommandBinding (contexto e encaminhamento)
    -> ação nativa do Krita
    -> canvas, histórico, camadas e arquivos .kra originais
```

`KisStudioActionAdapter` registra 24 comandos em cada janela, depois
do registro das ações nativas e antes de construir o XMLGUI.
`KisStudioCommandBinding` é o ponto comum de encaminhamento: só executa
se a ação nativa estiver disponível, habilitada e o contexto permitir.
O ícone e o estado marcado acompanham a ação nativa, inclusive quando
ela é acionada por atalho ou pelo menu original. Caso a ação seja
destruída ou ausente, a apresentação fica desativada. Não há estado
independente de pintura nem novo atalho concorrente.

O adaptador atualiza os contextos quando a vista, a camada, o conteúdo
dos nós ou a opção de leitura/escrita do documento mudam. Revalida
também antes de encaminhar cada clique. Recursos especiais como o
seletor de configurações de pincéis continuam usando os widgets nativos,
sem tentar reproduzi-los por uma QAction simples.

## Texto

- **Text**: ativa SvgTextTool. O clique no canvas usa a lógica nativa de
  inserção, inclusive a criação de camada vetorial quando necessária.
- **Edit Existing Text**: disponível em camada vetorial editável de
  documento gravável. Ativa a mesma ferramenta nativa; o usuário clica no
  objeto textual desejado. Não cria automaticamente uma segunda camada.
- **New Vector Layer**: solicita a criação de camada vetorial pelo comando
  original, que administra a operação e o histórico.

Uma camada vetorial ainda pode conter formas que não sejam texto;
o adaptador não promete que toda camada vetorial contenha um objeto textual.
A seleção direta de um objeto pelo painel de camadas será uma etapa separada.

## Verificação

- Contrato estático: IDs únicos, destinos declarados upstream, nove ações
  rápidas, XML e hash CMake coerentes, integração no build e menus originais.
- Teste Qt isolado: disparo único, estado compartilhado entre dois aliases,
  disponibilidade, destruição da ação nativa e mudança de contexto antes
  de clicar.
- O build integral no Windows e a homologação da aplicação gráfica são
  necessários para afirmar funcionamento completo no editor.
