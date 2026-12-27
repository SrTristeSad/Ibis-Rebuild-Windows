# Instruções permanentes do projeto

Leia README.md e docs/PRODUCT_SCOPE.md antes de desenvolver a interface,
o adaptador ou definir se uma etapa está concluída.

- Preserve o objetivo: experiência de ilustração familiar ao ibisPaint,
  com máxima paridade funcional, organização visual intuitiva e identidade
  própria. Não transforme este projeto em um aplicativo de desenho
  genérico ou em uma personalização da interface do Krita.
- Mantenha o núcleo Krita original (UPSTREAM.lock), a camada de simplificação
  separada e a interface própria, ambas em C++. Não altere códigos upstream
  para resolver questões de apresentação.
- Priorize o comportamento das ferramentas no uso real. Não considere
  uma API, um menu, um botão sem ação ou um formulário técnico como
  substitutos de um fluxo completo.
- Texto exige uma camada vetorial com múltiplos objetos independentes
  preservados ao salvar, abrir e transformar.
- Preserve o trabalho existente; não apague funcionalidades para
  implantar uma nova interface sem autorização.
- Para alterações funcionais, valide a arquitetura, operações nativas
  e testes de interação no Windows; registre limitações com honestidade.
  Use capturas reais da interface para avaliar mudanças de apresentação.
- Não declare paridade total apenas por testes verdes. Use os critérios
  verificáveis de docs/PRODUCT_SCOPE.md, e não porcentagens arbitrárias.
- Publique na main quando solicitado. Para modificações exclusivamente
  documentais, não gere um novo instalador sem necessidade.
