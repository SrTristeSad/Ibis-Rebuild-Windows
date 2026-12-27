# Instruções permanentes do projeto

Leia README.md, docs/PRODUCT_SCOPE.md e docs/EXPERIENCE_REFERENCE.md antes
de desenvolver a interface, o adaptador ou definir se uma etapa está concluída.

- Preserve o objetivo: experiência de ilustração familiar ao ibisPaint,
  com máxima paridade funcional e organização visual familiar. Não
  transforme este projeto em um aplicativo de desenho genérico ou em uma
  personalização da interface do Krita.
- Siga a ordem: primeiro validar o fluxo de trabalho e os controles, usando
  uma apresentação provisória visualmente distinta; depois aplicar a
  identidade artística escolhida pelo criador. Não antecipe decisões de
  marca, paleta definitiva ou personalização artística.
- Mantenha o núcleo Krita original (UPSTREAM.lock), a camada de simplificação
  separada e a interface própria, ambas em C++. Não altere códigos upstream
  para resolver questões de apresentação.
- Priorize o comportamento das ferramentas no uso real. Não considere
  uma API, um menu, um botão sem ação ou um formulário técnico como
  substitutos de um fluxo completo.
- Texto exige uma camada vetorial com múltiplos objetos independentes
  preservados ao salvar, abrir e transformar.
- Preserve integralmente a camada de simplificação C++ existente: ela é
  investimento do criador, não código descartável. Reutilize sua API e
  testes; só amplie ou refatore incrementalmente quando necessário,
  preservando compatibilidade, recursos e projetos salvos. Não substitua o
  adaptador nem apague funcionalidades para implantar uma nova interface.
- Use a matriz de docs/EXPERIENCE_REFERENCE.md para priorizar lacunas e
  registrar evidências. Não trate pesquisa documental como validação no
  Windows nem declare recursos concluídos sem testar.
- Para alterações funcionais, valide a arquitetura, operações nativas
  e testes de interação no Windows; registre limitações com honestidade.
  Use capturas reais da interface para avaliar mudanças de apresentação.
- Não declare paridade total apenas por testes verdes. Use os critérios
  verificáveis de docs/PRODUCT_SCOPE.md, e não porcentagens arbitrárias.
- Publique na main quando solicitado. Para modificações exclusivamente
  documentais, não gere um novo instalador sem necessidade.
